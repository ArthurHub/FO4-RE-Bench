// Round 17b (r17b), sinks: the event-sink Register/Unregister functions the 1.11.221 PDB names that FO4-CommonLib lacked.
// Each probe registers a sink of its own, finds it in the engine's source, unregisters it and finds it gone. The source
// is reached through a tested binding (GetEventSource) or through the global the engine keeps it in, and then proven by
// the RTTI of the game's own sinks already registered with it, by the engine's own Notify of the event (watched), or by
// the PDB-named accessor the source came from.

#include <algorithm>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/probe/Probe.h"
#include "core/re/Rtti.h"
#include "core/re/Watch.h"

namespace re_bench::probe
{
    namespace
    {
        /**
         * A sink of the probe's own. It lives for the session, so a source that is notifying on another thread while the
         * probe unregisters it (the engine defers the removal then) never calls a destroyed sink.
         */
        template <class E>
        class OwnSink final : public RE::BSTEventSink<E>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(const E&, RE::BSTEventSource<E>*) override
            {
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        std::string readString(std::uintptr_t address)
        {
            std::string text;
            for (auto c = REL::guarded_read<char>(address); c && *c && text.size() < 300; c = REL::guarded_read<char>(++address)) {
                text += *c;
            }
            return text;
        }

        /**
         * The decorated names of an object's class and all its bases, from the RTTI of the game's exe. Empty for an object
         * of another module, such as this probe's sink or another mod's.
         */
        std::vector<std::string> baseNames(const void* a_object)
        {
            const auto image = REL::Module::get().base();
            const auto vtable = REL::guarded_read<std::uintptr_t>(a_object);
            const auto locator = vtable ? REL::guarded_read<std::uintptr_t>(*vtable - sizeof(std::uintptr_t)) : std::nullopt;
            const auto itself = locator ? REL::guarded_read<std::uint32_t>(*locator + 0x14) : std::nullopt;
            if (!itself || *locator - *itself != image) {
                return {};
            }
            const auto read = [&](const std::uintptr_t a_rva) {
                return REL::guarded_read<std::uint32_t>(image + a_rva).value_or(0);
            };
            const auto hierarchy = read(*locator - image + 0x10);
            const auto count = (std::min)(read(hierarchy + 0x08), 200u);
            const auto bases = read(hierarchy + 0x0C);
            std::vector<std::string> names;
            for (std::uint32_t i = 0; i < count; ++i) {
                const auto descriptor = read(read(bases + i * sizeof(std::uint32_t)));
                names.push_back(readString(image + descriptor + 0x10));
            }
            return names;
        }

        // BSTEventSource: the lock at 00, then three BSTArrays (data at +0, size at +10): sinks at 08, pending registers
        // at 20, pending unregisters at 38
        std::vector<const void*> arrayAt(const void* a_source, std::uintptr_t a_offset)
        {
            const auto base = reinterpret_cast<std::uintptr_t>(a_source) + a_offset;
            const auto data = REL::guarded_read<std::uintptr_t>(base).value_or(0);
            const auto size = REL::guarded_read<std::uint32_t>(base + 0x10).value_or(0);
            std::vector<const void*> out;
            for (std::uint32_t i = 0; data && i < size && i < 4096; ++i) {
                out.push_back(reinterpret_cast<const void*>(REL::guarded_read<std::uintptr_t>(data + i * sizeof(void*)).value_or(0)));
            }
            return out;
        }

        bool contains(const std::vector<const void*>& a_list, const void* a_item)
        {
            return std::ranges::find(a_list, a_item) != a_list.end();
        }

        /**
         * What a source's game sinks say about it: how many are BSTEventSink<the event> by RTTI, and the classes of the
         * ones that aren't (other modules' sinks have no RTTI here and are left out).
         */
        struct Identity
        {
            std::size_t fits = 0;
            std::string wrong;
            std::string classes;
        };

        Identity identify(const void* a_source, std::string_view a_event)
        {
            Identity out;
            const auto expected = std::format("?$BSTEventSink@{}@", a_event);
            for (const auto* sink : arrayAt(a_source, 0x08)) {
                const auto names = sink ? baseNames(sink) : std::vector<std::string>{};
                if (names.empty()) {
                    continue;
                }
                const auto name = re::rttiName(sink);
                out.classes += std::format("{} ", name ? name->name : names.front());
                if (std::ranges::any_of(names, [&](const std::string& a_name) {
                        return a_name.contains(expected);
                    })) {
                    ++out.fits;
                } else {
                    out.wrong += names.front() + " ";
                }
            }
            return out;
        }

        /**
         * One register / unregister cycle with the probe's own sink: "" when the sink was absent, then in the source (or
         * its pending registers while it notifies), then gone again; else what went wrong.
         */
        template <class E>
        std::string cycle(Context& ctx, std::string_view a_name, RE::BSTEventSource<E>* a_source, void (*a_register)(RE::BSTEventSink<E>*),
            void (*a_unregister)(RE::BSTEventSink<E>*))
        {
            static OwnSink<E> sink;
            if (!a_source) {
                return std::format("{}: no source", a_name);
            }
            const auto before = contains(arrayAt(a_source, 0x08), &sink) || contains(arrayAt(a_source, 0x20), &sink);
            const auto sinksBefore = arrayAt(a_source, 0x08).size();
            a_register(&sink);
            const auto inSinks = contains(arrayAt(a_source, 0x08), &sink);
            const auto inPending = contains(arrayAt(a_source, 0x20), &sink);
            const auto sinksWith = arrayAt(a_source, 0x08).size();
            a_unregister(&sink);
            const auto afterSinks = contains(arrayAt(a_source, 0x08), &sink);
            const auto afterPending = contains(arrayAt(a_source, 0x20), &sink);
            const auto deferred = contains(arrayAt(a_source, 0x38), &sink);
            ctx.note(std::string{ a_name },
                std::format("sinks {} -> {}; registered: in sinks {}, pending {}; unregistered: in sinks {}{}, pending {}",
                    sinksBefore,
                    sinksWith,
                    inSinks,
                    inPending,
                    afterSinks,
                    deferred ? " (removal deferred: notifying)" : "",
                    afterPending));
            if (before) {
                return std::format("{}: the probe's sink was there before", a_name);
            }
            if (!inSinks && !inPending) {
                return std::format("{}: Register didn't add the sink to this source", a_name);
            }
            if ((afterSinks && !deferred) || afterPending) {
                return std::format("{}: Unregister didn't remove the sink", a_name);
            }
            return {};
        }

        /**
         * A source the probe reaches through the engine's global: a cycle, then the game's sinks prove it is the event's
         * source. Passes when they do; with no game sink there it skips, or passes with a_named when the source came
         * from an accessor the PDB names for that event, which is the proof then.
         */
        template <class E>
        Step judged(Context& ctx, std::string_view a_name, std::string_view a_event, RE::BSTEventSource<E>* a_source, void (*a_register)(RE::BSTEventSink<E>*),
            void (*a_unregister)(RE::BSTEventSink<E>*), std::string_view a_named = {})
        {
            if (const auto bad = cycle(ctx, a_name, a_source, a_register, a_unregister); !bad.empty()) {
                return Step::fail(bad);
            }
            const auto identity = identify(a_source, a_event);
            ctx.note("game sinks", identity.classes.empty() ? "none" : identity.classes);
            if (!identity.wrong.empty()) {
                return Step::fail(std::format("{}: the source holds sinks of another event: {}", a_name, identity.wrong));
            }
            if (identity.fits == 0 && !a_named.empty()) {
                return Step::pass(std::format("{}: {}", a_name, a_named));
            }
            if (identity.fits == 0) {
                return Step::skip(std::format("{}: the cycle worked, but no game sink is registered with the source this session to prove it is the event's", a_name));
            }
            return Step::pass(std::format("{}: the sink went in and out of the source that holds {} game sink(s) of the event", a_name, identity.fits));
        }

        template <class E>
        RE::BSTEventSource<E>* sourceAt(std::uintptr_t a_object, std::uintptr_t a_offset)
        {
            return a_object ? reinterpret_cast<RE::BSTEventSource<E>*>(a_object + a_offset) : nullptr;
        }

        std::uintptr_t globalObject(REL::RelocationID a_id)
        {
            REL::Relocation<std::uintptr_t*> global{ a_id };
            return REL::guarded_read<std::uintptr_t>(global.address()).value_or(0);
        }

        Step boundSources(Context& ctx)
        {
            namespace W = RE::Workshop;
            std::string bad;
            const auto add = [&](const std::string& a_text) {
                if (!a_text.empty()) {
                    bad += a_text + "; ";
                }
            };
            add(cycle(ctx, "ItemRepaired", W::ItemRepairedEvent::GetEventSource(), &W::RegisterForItemRepaired, &W::UnregisterForItemRepaired));
            add(cycle(ctx, "ItemGrabbed", W::ItemGrabbedEvent::GetEventSource(), &W::RegisterForItemGrabbed, &W::UnregisterForItemGrabbed));
            add(cycle(ctx, "PowerOn", W::PowerOnEvent::GetEventSource(), &W::RegisterForPowerOn, &W::UnregisterForPowerOn));
            add(cycle(ctx, "PowerOff", W::PowerOffEvent::GetEventSource(), &W::RegisterForPowerOff, &W::UnregisterForPowerOff));
            add(cycle(ctx, "BuildableArea", W::BuildableAreaEvent::GetEventSource(), &W::RegisterForBuildableAreaEvent, &W::UnregisterForBuildableAreaEvent));
            add(cycle(ctx, "PlacementStatus", W::PlacementStatusEvent::GetEventSource(), &W::RegisterForPlacementStatusEvent, &W::UnregisterForPlacementStatusEvent));
            add(cycle(ctx,
                "BGSInventoryItemEvent",
                RE::BGSInventoryItemEvent::GetEventSource(),
                &RE::BGSInventoryItemEvent::RegisterSink,
                &RE::BGSInventoryItemEvent::UnregisterSink));
            if (!bad.empty()) {
                return Step::fail(bad);
            }
            return Step::pass("each pair adds the sink to the source FO4-CommonLib's tested GetEventSource gives and removes it");
        }

        /**
         * Archive2's manager (OG 455726 / NG 2703380, the Index at 08 by RTTI) holds the sources of Archive2::RegisteredEvent,
         * ArchiveRegisteredEvent and ClearRegistryEvent at 1C68 / 1CC0 / 1D70 (1.11.x 7068 / 70C0 / 7170), as the
         * functions' own `add` says on each runtime. The Index is a sink of the first and the last.
         */
        Step archiveSources(Context& ctx)
        {
            const auto manager = globalObject(REL::RelocationID(455726, 2703380));
            const auto* index = manager ? reinterpret_cast<const void*>(manager + 8) : nullptr;
            const auto indexName = index ? re::rttiName(index) : std::nullopt;
            ctx.note("manager's Index", indexName ? indexName->name : "none");
            if (!indexName || !indexName->name.contains("Archive2::Index")) {
                return Step::fail("Archive2's manager or its Index isn't there");
            }
            const std::uintptr_t ae = REL::Module::IsAE() ? 0x5400 : 0;
            auto* registered = sourceAt<RE::BSResource::Archive2::RegisteredEvent>(manager, 0x1C68 + ae);
            auto* archive = sourceAt<RE::BSResource::ArchiveRegisteredEvent>(manager, 0x1CC0 + ae);
            auto* clear = sourceAt<RE::BSResource::Archive2::ClearRegistryEvent>(manager, 0x1D70 + ae);
            std::string bad;
            for (const auto& text :
                { cycle(ctx, "Archive2::RegisteredEvent", registered, &RE::BSResource::RegisterArchive2RegisteredEvent, &RE::BSResource::UnregisterArchive2RegisteredEvent),
                    cycle(ctx, "ArchiveRegisteredEvent", archive, &RE::BSResource::RegisterArchiveRegisteredEventSink, &RE::BSResource::UnregisterArchiveRegisteredEventSink),
                    cycle(ctx, "ClearRegistryEvent", clear, &RE::BSResource::RegisterClearArchiveRegistryEventSink, &RE::BSResource::UnregisterClearArchiveRegistryEventSink) }) {
                if (!text.empty()) {
                    bad += text + "; ";
                }
            }
            if (!bad.empty()) {
                return Step::fail(bad);
            }
            // the Index's two sink parts: BSTEventSink<RegisteredEvent> at 08, BSTEventSink<ClearRegistryEvent> at 10
            const auto indexInRegistered = contains(arrayAt(registered, 0x08), index);
            const auto indexInClear = contains(arrayAt(clear, 0x08), reinterpret_cast<const void*>(manager + 0x10));
            const auto archiveIdentity = identify(archive, "UArchiveRegisteredEvent@BSResource");
            ctx.note("Index registered", std::format("with RegisteredEvent {}, with ClearRegistryEvent {}", indexInRegistered, indexInClear));
            ctx.note("ArchiveRegisteredEvent's game sinks", archiveIdentity.classes.empty() ? "none" : archiveIdentity.classes);
            if (!indexInRegistered || !indexInClear || !archiveIdentity.wrong.empty()) {
                return Step::fail("the Index isn't a sink of the two sources, or the third holds sinks of another event");
            }
            return Step::pass("the three pairs add the sink to the manager's sources and remove it; the Index is registered with two of them");
        }

        /**
         * The name finder (OG 868643 / NG 2703390) holds NameFoundEvent's source at 10 on every runtime.
         */
        Step nameFound(Context& ctx)
        {
            const auto finder = globalObject(REL::RelocationID(868643, 2703390));
            return judged(ctx,
                "NameFoundEvent",
                "UNameFoundEvent@BSResource",
                sourceAt<RE::BSResource::NameFoundEvent>(finder, 0x10),
                &RE::BSResource::RegisterNameFoundEventSink,
                &RE::BSResource::UnregisterNameFoundEventSink);
        }

        /**
         * BSTEventSource<BSStaticTriShapeDB::PSGRegisteredEvent>::Notify (the 1.11.221 PDB's name; OG 925614 / NG
         * 2275393, VR alike), whose one caller is the geometry-file registration lambda (OG 414513): the engine sends the
         * event while it registers a geometry file (Main_RegisterResourceArchives, RegisterAdditionalArchivesForFile).
         */
        re::WatchSpec psgNotifySpec()
        {
            const REL::Relocation<std::uintptr_t> notify{ REL::RelocationID(925614, 2275393) };
            return { .binding = "BSTEventSource<BSStaticTriShapeDB::PSGRegisteredEvent>::Notify",
                .function = notify.address(),
                .prologues = { "4889542410", "488BC4574154", "488BC4574154", "4889542410" } };
        }

        void psgAtLoad()
        {
            if (auto& watch = re::installWatch(psgNotifySpec(), true); !watch.written()) {
                logger::warn("REBench load watch {}: {}", psgNotifySpec().binding, watch.failure());
            }
        }

        /**
         * BSStaticTriShapeDB's manager (OG 1252909 / NG 2704173) holds PSGRegisteredEvent's source at 38 on every runtime.
         * TESDataHandler's listener is registered there only while RegisterAdditionalArchivesForFile runs, so the source
         * is proven by the engine's own Notify of the event, watched since plugin load, running on that very source.
         */
        Step psgRegistered(Context& ctx)
        {
            const auto manager = globalObject(REL::RelocationID(1252909, 2704173));
            auto* source = sourceAt<RE::BSStaticTriShapeDB::PSGRegisteredEvent>(manager, 0x38);
            const auto judgedBySinks = judged(ctx,
                "PSGRegisteredEvent",
                "UPSGRegisteredEvent@BSStaticTriShapeDB",
                source,
                &RE::BSStaticTriShapeDB::RegisterPSGRegisteredEvent,
                &RE::BSStaticTriShapeDB::UnregisterPSGRegisteredEvent);
            if (judgedBySinks.outcome != Step::Outcome::Skip) {
                return judgedBySinks;
            }
            const auto& watch = re::installWatch(psgNotifySpec(), true);
            if (!watch.written()) {
                return Step::skip("PSGRegisteredEvent: the cycle worked, no game sink is registered, and the Notify watch isn't written (" + watch.failure() + ")");
            }
            const auto calls = watch.recent();
            const auto at = reinterpret_cast<std::uint64_t>(source);
            const auto others = std::ranges::count_if(calls, [&](const re::WatchCall& a_call) {
                return a_call.args[0] != at;
            });
            ctx.note("Notify", std::format("{} calls since plugin load ({} kept), {} of them on another source", watch.calls(), calls.size(), others));
            if (calls.empty()) {
                return Step::skip(
                    "PSGRegisteredEvent: the cycle worked, but the engine notified no PSGRegisteredEvent since plugin load (no geometry file "
                    "registered, or the session's aLoadTimeProbes left the watch out)");
            }
            if (others != 0) {
                return Step::fail("PSGRegisteredEvent: the engine's Notify of the event ran on another source than the one the sink went in and out of");
            }
            return Step::pass(std::format("PSGRegisteredEvent: the sink went in and out of the source the engine's Notify of the event ran on ({} calls)", watch.calls()));
        }

        /**
         * BSTSingletonImplicit<BSCoreMessage::MessageSource>::QInstance (OG 1415576 / NG 2268022) gives the static
         * source. Its lock is a CRITICAL_SECTION (0x28 bytes) where BSTEventSource has a spin lock (8), so the three arrays
         * sit at 28 / 40 / 58 and the notifying flag at 70 (its constructor, OG 659342, and register function on all
         * four exes): the source is viewed from +0x20. Nothing in the exes notifies it, and the warnings handler's sink
         * registers only through a thunk nothing calls, so the source is proven by the PDB-named accessor itself.
         */
        Step coreMessage(Context& ctx)
        {
            using Instance = std::uintptr_t (*)();
            REL::Relocation<Instance> instance{ REL::RelocationID(1415576, 2268022) };
            return judged(ctx,
                "BSCoreMessage::Event",
                "UEvent@BSCoreMessage",
                sourceAt<RE::BSCoreMessage::Event>(instance(), 0x20), // the view's sinks (08), pending (20, 38) and flag (50) land on 28 / 40 / 58 / 70
                &RE::BSCoreMessage::RegisterSink,
                &RE::BSCoreMessage::UnregisterSink,
                "the sink went in and out of BSTSingletonImplicit<BSCoreMessage::MessageSource>'s instance (the PDB's accessor, not the binding's path); "
                "the exe registers no game sink there and never notifies it");
        }

        /**
         * Workshop::QSource<ItemScrappedEvent> (OG 348916 / NG 2195291, VR 0x239E70), which CL doesn't bind.
         */
        Step itemScrapped(Context& ctx)
        {
            using Source = RE::BSTEventSource<RE::Workshop::ItemScrappedEvent>* (*)();
            REL::Relocation<Source> source{ REL::VariantID(348916, 2195291, 0x239E70) };
            return judged(ctx,
                "ItemScrappedEvent",
                "UItemScrappedEvent@Workshop",
                source(),
                &RE::Workshop::RegisterForItemScrappedEvent,
                &RE::Workshop::UnregisterForItemScrappedEvent);
        }

        /**
         * Workshop::QSource<PickRefUpdateEvent> (OG 1572336 / NG 2195292, VR 0x239F10): the workshop's own source, not the
         * player's; WorkshopMenu registers with it while open.
         */
        Step pickRefChange(Context& ctx)
        {
            using Source = RE::BSTEventSource<RE::PickRefUpdateEvent>* (*)();
            REL::Relocation<Source> source{ REL::VariantID(1572336, 2195292, 0x239F10) };
            return judged(ctx,
                "PickRefUpdateEvent",
                "UPickRefUpdateEvent@",
                source(),
                &RE::Workshop::RegisterForPickRefChangeEvent,
                &RE::Workshop::UnregisterForPickRefChangeEvent);
        }
    }

    REBENCH_PROBE("R17b", "sinks-bound-sources", Safety::Mutating,
        { .kind = Kind::Call,
            .frameBudget = 5,
            .description = "Workshop's six new Register/Unregister pairs and BGSInventoryItemEvent's add and remove a sink in the source of the tested GetEventSource" },
        boundSources);

    REBENCH_PROBE("R17b", "sinks-archive", Safety::Mutating,
        { .kind = Kind::Call,
            .frameBudget = 5,
            .description = "BSResource's Archive2 registered / archive registered / clear-registry sink pairs work on Archive2's manager's sources (Index by RTTI)" },
        archiveSources);

    REBENCH_PROBE("R17b", "sinks-name-found", Safety::Mutating,
        { .kind = Kind::Call, .frameBudget = 5, .description = "BSResource::Register/UnregisterNameFoundEventSink on the name finder's source, proven by the game's sinks" },
        nameFound);

    REBENCH_PROBE("R17b", "sinks-psg", Safety::Mutating,
        { .kind = Kind::Load,
            .frameBudget = 5,
            .description = "BSStaticTriShapeDB::Register/UnregisterPSGRegisteredEvent on the manager's source, proven by TESDataHandler's listener or by "
                           "the engine's Notify of PSGRegisteredEvent (watched from plugin load) running on that source",
            .atLoad = psgAtLoad },
        psgRegistered);

    REBENCH_PROBE("R17b", "sinks-core-message", Safety::Mutating,
        { .kind = Kind::Call,
            .frameBudget = 5,
            .description = "BSCoreMessage::Register/UnregisterSink on BSTSingletonImplicit<BSCoreMessage::MessageSource>'s instance (its arrays past a "
                           "CRITICAL_SECTION), proven by the PDB-named accessor or the warnings handler's sink" },
        coreMessage);

    REBENCH_PROBE("R17b", "sinks-workshop-scrapped", Safety::Mutating,
        { .kind = Kind::Call,
            .frameBudget = 5,
            .description = "Workshop::Register/UnregisterForItemScrappedEvent on the workshop's ItemScrappedEvent source, proven by the misc-stat handler" },
        itemScrapped);

    REBENCH_PROBE("R17b", "sinks-workshop-pickref", Safety::Mutating,
        { .kind = Kind::Call,
            .frameBudget = 5,
            .description =
                "Workshop::Register/UnregisterForPickRefChangeEvent on the workshop's PickRefUpdateEvent source, proven by WorkshopMenu's or MultiActivateManager's sink" },
        pickRefChange);
}
