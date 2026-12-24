// Round 17a (R17a), group workshop: Workshop::ExtraData::SaveGame, watched while a save of the probe's own writes a
// settlement workshop whose data the probe marked changed, and called on that data into a buffer of the probe's own: its
// frame against the extra's fields and the tested save writers, its bytes against the bytes the engine's call wrote.

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <format>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "core/common/CommonUtils.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/re/Watch.h"

namespace re_bench::probe::r17a_workshop
{
    namespace
    {
        using namespace d_common;

        RE::PlayerCharacter& player()
        {
            return *RE::PlayerCharacter::GetSingleton();
        }

        std::string formText(const RE::TESForm* a_form)
        {
            return a_form ? std::format("{:08X}", a_form->GetFormID()) : "none";
        }

        const void* ptr(const std::uint64_t a_arg)
        {
            return reinterpret_cast<const void*>(a_arg);
        }

        /**
         * A BGSSaveGameBuffer of the probe's own (as R14's save probes make one): the engine's constructor and destructor,
         * in storage of a BGSSaveFormBuffer's size. Its vtable is BGSSaveGameBuffer's, which tells its calls from a save's.
         */
        class OwnSaveBuffer
        {
        public:
            OwnSaveBuffer()
            {
                static REL::Relocation<void* (*)(void*)> ctor{ RE::BGSSaveGameBuffer::ConstructorID };
                _buffer = static_cast<RE::BGSSaveGameBuffer*>(ctor(_storage.data()));
                _buffer->ExpandBuffer(256);
            }

            OwnSaveBuffer(const OwnSaveBuffer&) = delete;
            OwnSaveBuffer& operator=(const OwnSaveBuffer&) = delete;

            ~OwnSaveBuffer()
            {
                static REL::Relocation<void (*)(void*)> dtor{ RE::BGSSaveGameBuffer::DestructorID };
                dtor(_buffer);
            }

            RE::BGSSaveGameBuffer* get() const
            {
                return _buffer;
            }

            RE::BGSSaveFormBuffer* asForm() const
            {
                return reinterpret_cast<RE::BGSSaveFormBuffer*>(_buffer);
            }

            [[nodiscard]] std::vector<std::uint8_t> bytes() const
            {
                const auto* data = static_cast<const std::uint8_t*>(_buffer->buffer);
                return { data, data + _buffer->bufferPosition };
            }

        private:
            alignas(8) std::array<std::byte, sizeof(RE::BGSSaveFormBuffer)> _storage{};
            RE::BGSSaveGameBuffer* _buffer = nullptr;
        };

        RE::Workshop::ExtraData* workshopExtra(RE::TESObjectREFR& a_workshop)
        {
            return a_workshop.extraList ? a_workshop.extraList->GetByType<RE::Workshop::ExtraData>() : nullptr;
        }

        bool workshopMenuOpen()
        {
            return RE::UI::GetSingleton()->GetMenuOpen<RE::WorkshopMenu>();
        }

        /**
         * Answers an open message box with its first button (the workshop tutorial), as R16a/workshop-power does.
         */
        void answerMessageBox()
        {
            const auto ui = RE::UI::GetSingleton();
            if (!ui->GetMenuOpen<RE::MessageBoxMenu>()) {
                return;
            }
            const auto box = ui->GetMenu<RE::MessageBoxMenu>();
            if (auto* menu = static_cast<RE::MessageBoxMenu*>(box.get()); menu && menu->GetCurrentMessage()) {
                menu->OnButtonPress(0);
            } else {
                RE::UIMessageQueue::GetSingleton()->AddMessage(RE::MessageBoxMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide);
            }
        }

        /**
         * The watch R14/save-extra-save-load also writes (the same binding, so the two share one hook; each run sets its
         * own after-check).
         */
        re::WatchSpec saveSpec()
        {
            return { .binding = "Workshop::ExtraData::SaveGame",
                .function = REL::Relocation<std::uintptr_t>{ REL::RelocationID(1460918, 2195010) }.address(),
                .prologues = { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } };
        }

        /**
         * What the watch's after-check saw of the engine's calls (a save's form buffers; the probe's own buffer is
         * skipped), read on the saving thread while the buffer is live.
         */
        struct SaveSeen
        {
            std::mutex lock;
            std::uint64_t extra = 0;
            std::uint32_t workshop = 0;
            std::uint32_t calls = 0;
            std::uint32_t onWorkshop = 0;
            std::string wrong;
            // the buffer's bytes up to its position after the call on the workshop's data (at most 1 MB)
            std::vector<std::uint8_t> written;
        };

        void keepSaveCheck(re::Watch& a_watch, const std::shared_ptr<SaveSeen>& a_seen)
        {
            a_watch.setAfter([a_seen](const re::WatchCall& a_call) {
                auto* buffer = reinterpret_cast<RE::BGSSaveGameBuffer*>(a_call.args[1]);
                const auto bufferClass = className(buffer);
                if (bufferClass == "BGSSaveGameBuffer") {
                    return;
                }
                const std::scoped_lock lock(a_seen->lock);
                ++a_seen->calls;
                if (bufferClass != "BGSSaveFormBuffer" || className(ptr(a_call.args[0])) != "Workshop::ExtraData") {
                    if (a_seen->wrong.empty()) {
                        a_seen->wrong = std::format("called on a {} with a {}", className(ptr(a_call.args[0])), bufferClass);
                    }
                    return;
                }
                if (a_call.args[0] != a_seen->extra) {
                    return;
                }
                const auto* ref = buffer->GetReference();
                if (!ref || ref->GetFormID() != a_seen->workshop) {
                    if (a_seen->wrong.empty()) {
                        a_seen->wrong = std::format("the workshop's data went into the buffer of {}", formText(ref));
                    }
                    return;
                }
                ++a_seen->onWorkshop;
                const auto end = buffer->bufferPosition;
                const auto size = (std::min)(end, 1u << 20);
                const auto* data = static_cast<const std::uint8_t*>(buffer->buffer);
                a_seen->written.assign(data + end - size, data + end);
            });
        }

        struct ExtraSaveState
        {
            int phase = 0;
            std::uint32_t since = 0;
            bool moved = false;
            bool started = false;
            std::optional<RE::NiPoint3> movedFrom;
            bool movedBack = false;
            std::uint32_t lastOpen = 0;
            RE::ObjectRefHandle workshop;
            std::string name;
            int settled = 0;
            std::shared_ptr<SaveSeen> seen = std::make_shared<SaveSeen>();
            std::optional<Step> outcome;
        };

        /**
         * The settlement workshop with a Workshop::ExtraData near the player, or Sanctuary's; else the first found.
         */
        RE::TESObjectREFR* findWorkshop(Context& a_ctx, bool& a_hasData)
        {
            auto* nearest = RE::Workshop::FindNearestValidWorkshop(player());
            RE::Workshop::StartWorkshopStatus status{};
            auto* nearby = RE::Workshop::FindNearbyWorkshop(status);
            auto* sanctuary = RE::TESForm::GetFormByID<RE::TESObjectREFR>(0x000250FE);
            a_ctx.note("workshop search",
                std::format("FindNearestValidWorkshop {}, FindNearbyWorkshop {}, Sanctuary's {}", formText(nearest), formText(nearby), formText(sanctuary)));
            for (auto* candidate : { nearest, nearby, sanctuary }) {
                if (candidate && workshopExtra(*candidate)) {
                    a_hasData = true;
                    return candidate;
                }
            }
            a_hasData = false;
            return nearest ? nearest : nearby ? nearby : sanctuary;
        }

        /**
         * The direct call on the workshop's data into a buffer of the probe's own, judged: its first dword is the number
         * of power grids, at least 13 bytes per grid follow (each PowerGrid::SaveGame writes a count, two floats and a
         * variable-sized count), and it ends with the deleted items as the tested writers write them (a count, then each
         * item's SaveFormID and count). Then the engine's save of the same data must have written these bytes last.
         */
        std::optional<std::string> judgeDirect(Context& ctx, RE::Workshop::ExtraData& a_extra, const SaveSeen& a_seen)
        {
            OwnSaveBuffer own;
            a_extra.SaveGame(own.asForm());
            const auto bytes = own.bytes();
            OwnSaveBuffer tested;
            const auto deleted = static_cast<std::uint32_t>(a_extra.deletedItems.size());
            tested.get()->SaveDataEndian(&deleted, 4);
            for (auto* item : a_extra.deletedItems) {
                tested.get()->SaveFormID(item ? item->formID : 0);
                const std::uint32_t count = item ? item->count : 0;
                tested.get()->SaveDataEndian(&count, 4);
            }
            const auto tail = tested.bytes();
            const auto grids = static_cast<std::uint32_t>(a_extra.powerGrid.size());
            std::uint32_t head = 0;
            if (bytes.size() >= 4) {
                std::memcpy(&head, bytes.data(), 4);
            }
            const bool tailMatches = bytes.size() >= tail.size() && std::equal(tail.begin(), tail.end(), bytes.end() - static_cast<std::ptrdiff_t>(tail.size()));
            const auto between = bytes.size() >= 4 + tail.size() ? bytes.size() - 4 - tail.size() : 0;
            ctx.note("direct call",
                std::format("{} bytes: power grids {} (the extra has {}), {} bytes of grids, deleted items {} as the tested writers write them {}",
                    bytes.size(),
                    head,
                    grids,
                    between,
                    deleted,
                    tailMatches));
            if (head != grids || !tailMatches || between < 13 * static_cast<std::size_t>(grids)) {
                return "the direct call's bytes aren't the grid count, the grids and the deleted items the extra holds";
            }
            const bool engineSame =
                a_seen.written.size() >= bytes.size() && std::equal(bytes.begin(), bytes.end(), a_seen.written.end() - static_cast<std::ptrdiff_t>(bytes.size()));
            ctx.note("the save's bytes", std::format("the last {} bytes the save's call wrote are the direct call's {}", bytes.size(), engineSame));
            if (!engineSame) {
                return "the save's call on the workshop's data wrote other bytes than the direct call";
            }
            return std::nullopt;
        }

        Step finishExtraSave(Context& ctx, ExtraSaveState& a_state)
        {
            if (workshopMenuOpen()) {
                answerMessageBox();
                if ((ctx.frame() - a_state.since) % 60 == 0) {
                    RE::Workshop::RequestExitWorkshop(false);
                }
                if (ctx.frame() - a_state.since < 600) {
                    return Step::next();
                }
            }
            if (a_state.movedFrom && !a_state.movedBack) {
                for (const auto& [axis, value] : { std::pair{ 'x', a_state.movedFrom->x }, std::pair{ 'y', a_state.movedFrom->y }, std::pair{ 'z', a_state.movedFrom->z } }) {
                    RE::Console::ExecuteCommand(std::format("player.setpos {} {:.1f}", axis, value).c_str());
                }
                a_state.movedBack = true;
                a_state.since = ctx.frame();
                return Step::next();
            }
            if (a_state.movedFrom && ctx.frame() - a_state.since < 120) {
                return Step::next();
            }
            return a_state.outcome.value_or(Step::fail("no outcome"));
        }

        Step extraSaveStep(Context& ctx)
        {
            constexpr int SETTLING_FRAMES = 60;
            constexpr std::uint32_t SAVING_FRAMES = 1800;
            auto& state = ctx.state<ExtraSaveState>();
            if (state.outcome) {
                return finishExtraSave(ctx, state);
            }
            auto& watch = re::installWatch(saveSpec());
            auto* manager = RE::BGSSaveLoadManager::GetSingleton();
            const auto waited = ctx.frame() - state.since;
            const auto advance = [&](const int a_phase) {
                state.phase = a_phase;
                state.since = ctx.frame();
                return Step::next();
            };
            const auto end = [&](Step a_outcome) {
                state.outcome = std::move(a_outcome);
                state.since = ctx.frame();
                return Step::next();
            };
            answerMessageBox();
            switch (state.phase) {
            case 0: {
                if (!watch.written()) {
                    return Step::fail("no hook on Workshop::ExtraData::SaveGame: " + watch.failure());
                }
                if (!manager || manager->simulatedMode) {
                    return Step::fail("no save manager, or it only measures");
                }
                bool hasData = false;
                auto* found = findWorkshop(ctx, hasData);
                if (!hasData && !state.moved && found && !RE::Workshop::FindNearestValidWorkshop(player())) {
                    // StartWorkshop makes the data, inside the workbench's buildable area only: go there first
                    state.movedFrom = player().data.location;
                    RE::Console::ExecuteCommand(std::format("player.moveto {:08X}", found->GetFormID()).c_str());
                    state.moved = true;
                    return advance(1);
                }
                if (!hasData && found && !state.started) {
                    state.started = true;
                    RE::Workshop::StartWorkshop(found);
                    return advance(2);
                }
                if (!hasData) {
                    return end(Step::fail("no workshop with Workshop::ExtraData: run it in a settlement (coc SanctuaryExt)"));
                }
                auto* extra = workshopExtra(*found);
                state.workshop = RE::ObjectRefHandle(found);
                ctx.note("workshop", std::format("{}: {} power grids, {} deleted items", formText(found), extra->powerGrid.size(), extra->deletedItems.size()));
                {
                    const std::scoped_lock lock(state.seen->lock);
                    state.seen->extra = reinterpret_cast<std::uint64_t>(extra);
                    state.seen->workshop = found->GetFormID();
                    state.seen->calls = 0;
                    state.seen->onWorkshop = 0;
                    state.seen->wrong.clear();
                    state.seen->written.clear();
                }
                keepSaveCheck(watch, state.seen);
                // ExtraDataList::SaveGame writes an extra only when the reference's change flags meet its type's mask (VR
                // 0x9CC97, the table at 0x36F70D0): kWorkshop's is kRefrExtraWorkshop
                found->AddChange(RE::CHANGE_TYPES::kRefrExtraWorkshop);
                state.name = ctx.makeSaveName();
                RE::Console::ExecuteCommand(std::format("save \"{}\"", state.name).c_str());
                return advance(4);
            }
            case 1:
                // after the move: the cells around the workshop load (no LoadingMenu) before the search runs again
                if (RE::UI::GetSingleton()->GetMenuOpen("LoadingMenu")) {
                    state.since = ctx.frame();
                    return Step::next();
                }
                return waited < 180 ? Step::next() : advance(0);
            case 2:
                // workshop mode opened to make the workshop's data: out again
                if (!workshopMenuOpen() || waited < 30) {
                    return waited < 500 ? Step::next() : end(Step::fail("StartWorkshop opened no WorkshopMenu to make the workshop's data"));
                }
                RE::Workshop::RequestExitWorkshop(false);
                return advance(3);
            case 3:
                if (workshopMenuOpen()) {
                    if (waited % 60 == 59) {
                        RE::Workshop::RequestExitWorkshop(false);
                    }
                    state.lastOpen = ctx.frame();
                    return waited < 600 ? Step::next() : end(Step::fail("WorkshopMenu didn't close"));
                }
                return ctx.frame() - state.lastOpen < 60 ? Step::next() : advance(0);
            case 4: {
                const auto* recent = manager->mostRecentSaveGame;
                state.settled = recent && std::string_view(recent).contains(state.name) ? state.settled + 1 : 0;
                if (state.settled < SETTLING_FRAMES) {
                    if (waited < SAVING_FRAMES) {
                        return Step::next();
                    }
                    ctx.destroySave(state.name, [&] {
                        manager->DeleteSaveFile(state.name.c_str());
                    });
                    return end(Step::fail(std::format("the save wasn't written, the last is {}", recent ? recent : "none")));
                }
                ctx.destroySave(state.name, [&] {
                    manager->DeleteSaveFile(state.name.c_str());
                });
                const auto workshop = state.workshop ? state.workshop.get() : RE::NiPointer<RE::TESObjectREFR>();
                auto* extra = workshop ? workshopExtra(*workshop) : nullptr;
                if (!extra || reinterpret_cast<std::uint64_t>(extra) != state.seen->extra) {
                    return end(Step::fail("the workshop's data changed or went during the save"));
                }
                std::string wrong;
                std::uint32_t calls = 0;
                std::uint32_t onWorkshop = 0;
                {
                    const std::scoped_lock lock(state.seen->lock);
                    wrong = state.seen->wrong;
                    calls = state.seen->calls;
                    onWorkshop = state.seen->onWorkshop;
                }
                ctx.note("the save's calls", std::format("{} in all, {} on the workshop's data in its own buffer{}{}", calls, onWorkshop, wrong.empty() ? "" : "; ", wrong));
                if (!wrong.empty()) {
                    return end(Step::fail("Workshop::ExtraData::SaveGame in the save: " + wrong));
                }
                if (onWorkshop == 0) {
                    return end(Step::fail("the save never wrote the workshop's data (marked changed) through Workshop::ExtraData::SaveGame"));
                }
                const std::scoped_lock lock(state.seen->lock);
                if (const auto why = judgeDirect(ctx, *extra, *state.seen)) {
                    return end(Step::fail(*why));
                }
                return end(
                    Step::pass("the save wrote the workshop's data through Workshop::ExtraData::SaveGame, into the workshop's own form buffer; the "
                               "direct call writes the grid count, the grids and the deleted items the extra holds, the same bytes"));
            }
            default:
                return Step::fail("no such phase");
            }
        }
    }

    // Workshop::ExtraData::SaveGame in a save of the probe's own and called directly on the same workshop's data
    REBENCH_PROBE("R17a", "workshop-extra-save", Safety::Mutating,
        {
            .kind = Kind::Hook,
            .needs = { "exterior" },
            .frameBudget = 6000,
            .byName = true,
            .description = "SAVES: a settlement workshop with Workshop::ExtraData (made by entering workshop mode once when it has none) marked changed "
                           "for it; a save of the probe's own calls Workshop::ExtraData::SaveGame on that data with the workshop's form buffer; the direct "
                           "call into the probe's own buffer writes the grid count, the grids and the deleted items (tested writers), the bytes the save "
                           "wrote; the save deleted",
        },
        extraSaveStep);
}
