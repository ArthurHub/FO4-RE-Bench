// Round 13 (R13), the 93 RTTI_IDs.h entries whose VR ID (the OG ID) the VR Address Library has no row
// for. 56 classes VR has are REL::VariantIDs with VR's type descriptor, 37 VR lacks have VR 0. One Safe probe reads
// each entry's type descriptor on the running game. The table is generated from the
// 1.10.163 exe's decorated names.

#include <cstdint>
#include <format>
#include <optional>
#include <regex>
#include <string>
#include <string_view>

#include "REL/Guarded.h"
#include "core/probe/Probe.h"

namespace re_bench::probe::r13_rtti93
{
    namespace
    {
        // MSVC's TypeDescriptor: the type_info vtable pointer, a spare pointer, then the decorated name
        constexpr std::uintptr_t TYPE_DESCRIPTOR_NAME_OFFSET = 0x10;
        // the entries of classes Fallout 4 VR has no type descriptor for, with VR 0
        constexpr int VR_LACKS = 37;

        /**
         * A decorated name without the hash of an anonymous namespace, which differs per build.
         */
        std::string withoutAnonymousHash(const std::string_view a_decorated)
        {
            static const std::regex hash{ R"(\?A0x[0-9a-fA-F]+@)" };
            return std::regex_replace(std::string{ a_decorated }, hash, "?A0x@");
        }

        /**
         * Up to 511 characters of a C string in the game's memory, read guarded; nullopt when unreadable.
         */
        std::optional<std::string> readText(const std::uintptr_t a_address)
        {
            std::string text;
            for (std::size_t i = 0; i < 511; ++i) {
                const auto c = REL::guarded_read<char>(a_address + i);
                if (!c) {
                    return std::nullopt;
                }
                if (*c == '\0') {
                    return text;
                }
                text.push_back(*c);
            }
            return text;
        }

        /**
         * Counts the entries whose address is a type descriptor of their class (type_info's vtable first, as in Actor's,
         * then the decorated name) and those with no address on this runtime, and keeps the first problem.
         */
        struct Checked
        {
            std::uintptr_t typeInfoVtable = 0;
            int rttis = 0;
            int withoutId = 0;
            std::string problem;

            /**
             * The type descriptor at `a_address` names `a_decorated`; `a_id` is the ID or VR offset, for the message.
             */
            void descriptor(const std::string_view a_decorated, const std::uintptr_t a_address, const std::uint64_t a_id)
            {
                const auto head = REL::guarded_read<std::uintptr_t>(a_address);
                const auto name = readText(a_address + TYPE_DESCRIPTOR_NAME_OFFSET);
                if (!head || *head != typeInfoVtable) {
                    problem = std::format("RTTI {}: {:#x} at {:#x} is no type descriptor", a_decorated, a_id, a_address);
                } else if (!name || withoutAnonymousHash(*name) != withoutAnonymousHash(a_decorated)) {
                    problem = std::format("RTTI {}: {:#x} holds {}", a_decorated, a_id, name ? *name : "nothing readable");
                } else {
                    ++rttis;
                }
            }

            /**
             * An RTTI entry by Address Library ID: an ID of 0 is counted, not resolved (resolving it stops the plugin).
             */
            void rtti(const std::string_view a_decorated, const REL::RelocationID& a_id)
            {
                if (!problem.empty()) {
                    return;
                }
                if (a_id.id() == 0) {
                    ++withoutId;
                    return;
                }
                descriptor(a_decorated, a_id.address(), a_id.id());
            }

            /**
             * An RTTI entry with VR's offset: the flat runtimes read it through their ID, VR as it is.
             */
            void rtti(const std::string_view a_decorated, const REL::VariantID& a_id)
            {
                if (!problem.empty()) {
                    return;
                }
                if (a_id.offset() == 0) {
                    ++withoutId;
                    return;
                }
                descriptor(a_decorated, a_id.address(), a_id.offset());
            }
        };

        /**
         * Reads every entry's type descriptor; on VR exactly VR_LACKS entries have no address, on flat none.
         */
        Step checkTables(Context& ctx)
        {
            Checked checked;
            const auto actor = REL::guarded_read<std::uintptr_t>(RE::RTTI::Actor.address());
            if (!actor) {
                return Step::fail("Actor's type descriptor is unreadable");
            }
            checked.typeInfoVtable = *actor;
            checked.rtti(".?AV?$BSAsyncRequest@V?$function@$$A6AXW4BNetResult@BSPlatform@@_KAEBVBSUserContent@2@@Z@std@@@BSPlatform@@",
                RE::RTTI::BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSUserContentconst___);
            checked.rtti(
                ".?AV?$BSAsyncRequest@V?$function@$$A6AXW4BNetResult@BSPlatform@@_KAEBV?$BSTArray@VBSLegalDocument@BSPlatform@@VBSTArrayHeapAllocator@@@@@Z@std@@@BSPlatform@@",
                RE::RTTI::BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSLegalDocument_BSTArrayHeapAllocator_const___);
            checked.rtti(
                ".?AV?$BSAsyncRequest@V?$function@$$A6AXW4BNetResult@BSPlatform@@_KAEBV?$BSTArray@VBSUserContent@BSPlatform@@VBSTArrayHeapAllocator@@@@@Z@std@@@BSPlatform@@",
                RE::RTTI::BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const___);
            checked.rtti(".?AV?$BSAsyncRequest@V?$function@$$A6AXW4BNetResult@BSPlatform@@_K@Z@std@@@BSPlatform@@",
                RE::RTTI::BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64___);
            checked.rtti(".?AV?$BSAsyncRequest@V?$function@$$A6AXW4BNetResult@BSPlatform@@_KPEBD@Z@std@@@BSPlatform@@",
                RE::RTTI::BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_charconst___);
            checked.rtti(
                ".?AU?$BSTSDMTraits@V?$CleanupQueue@UBaseObjectQueuePolicy@?A0x488c7b61@@VFormPointerCleanupPolicy@2@VDoNothingProcessPolicy@@VDoNothingPostCleanupPolicy@@@@U?$"
                "BSTSingletonSDMOpStaticBuffer@V?$CleanupQueue@UBaseObjectQueuePolicy@?A0x488c7b61@@VFormPointerCleanupPolicy@2@VDoNothingProcessPolicy@@"
                "VDoNothingPostCleanupPolicy@@@@@@@@",
                RE::RTTI::
                    BSTSDMTraits_CleanupQueue___BaseObjectQueuePolicy_A0x02971ddc__FormPointerCleanupPolicy_DoNothingProcessPolicy_DoNothingPostCleanupPolicy__BSTSingletonSDMOpStaticBuffer_CleanupQueue___BaseObjectQueuePolicy_A0x02971ddc__FormPointerCleanupPolicy_DoNothingProcessPolicy_DoNothingPostCleanupPolicy___);
            checked.rtti(
                ".?AU?$BSTSDMTraits@V?$CleanupQueue@UMovieResourceQueuePolicy@?A0x488c7b61@@VMovieResourceCleanupPolicy@2@VDoNothingProcessPolicy@@VQueuePostCleanupPolicy@2@@@U?$"
                "BSTSingletonSDMOpStaticBuffer@V?$CleanupQueue@UMovieResourceQueuePolicy@?A0x488c7b61@@VMovieResourceCleanupPolicy@2@VDoNothingProcessPolicy@@"
                "VQueuePostCleanupPolicy@2@@@@@@@",
                RE::RTTI::
                    BSTSDMTraits_CleanupQueue___MovieResourceQueuePolicy_A0x02971ddc__MovieResourceCleanupPolicy_DoNothingProcessPolicy_A0x02971ddc__QueuePostCleanupPolicy__BSTSingletonSDMOpStaticBuffer_CleanupQueue___MovieResourceQueuePolicy_A0x02971ddc__MovieResourceCleanupPolicy_DoNothingProcessPolicy_A0x02971ddc__QueuePostCleanupPolicy___);
            checked.rtti(
                ".?AU?$BSTSDMTraits@V?$CleanupQueue@UMuzzleFlashQueuePolicy@?A0x488c7b61@@VPointerCleanupPolicy@2@VDoNothingProcessPolicy@@VDoNothingPostCleanupPolicy@@@@U?$"
                "BSTSingletonSDMOpStaticBuffer@V?$CleanupQueue@UMuzzleFlashQueuePolicy@?A0x488c7b61@@VPointerCleanupPolicy@2@VDoNothingProcessPolicy@@VDoNothingPostCleanupPolicy@@"
                "@@@@@@",
                RE::RTTI::
                    BSTSDMTraits_CleanupQueue___MuzzleFlashQueuePolicy_A0x02971ddc__PointerCleanupPolicy_DoNothingProcessPolicy_DoNothingPostCleanupPolicy__BSTSingletonSDMOpStaticBuffer_CleanupQueue___MuzzleFlashQueuePolicy_A0x02971ddc__PointerCleanupPolicy_DoNothingProcessPolicy_DoNothingPostCleanupPolicy___);
            checked.rtti(
                ".?AU?$BSTSDMTraits@V?$CleanupQueue@UReferenceQueuePolicy@?A0x488c7b61@@VReferenceHandleCleanupPolicy@2@VReferenceHandleProcessPolicy@2@VQueuePostCleanupPolicy@2@@"
                "@U?$BSTSingletonSDMOpStaticBuffer@V?$CleanupQueue@UReferenceQueuePolicy@?A0x488c7b61@@VReferenceHandleCleanupPolicy@2@VReferenceHandleProcessPolicy@2@"
                "VQueuePostCleanupPolicy@2@@@@@@@",
                RE::RTTI::
                    BSTSDMTraits_CleanupQueue___ReferenceQueuePolicy_A0x02971ddc__ReferenceHandleCleanupPolicy_A0x02971ddc__ReferenceHandleProcessPolicy_A0x02971ddc__QueuePostCleanupPolicy__BSTSingletonSDMOpStaticBuffer_CleanupQueue___ReferenceQueuePolicy_A0x02971ddc__ReferenceHandleCleanupPolicy_A0x02971ddc__ReferenceHandleProcessPolicy_A0x02971ddc__QueuePostCleanupPolicy___);
            checked.rtti(
                ".?AU?$BSTSDMTraits@V?$CleanupQueue@UTempEffectQueuePolicy@?A0x488c7b61@@VDoNothingCleanupPolicy@@VTempEffectProcessPolicy@2@VDoNothingPostCleanupPolicy@@@@U?$"
                "BSTSingletonSDMOpStaticBuffer@V?$CleanupQueue@UTempEffectQueuePolicy@?A0x488c7b61@@VDoNothingCleanupPolicy@@VTempEffectProcessPolicy@2@"
                "VDoNothingPostCleanupPolicy@@@@@@@@",
                RE::RTTI::
                    BSTSDMTraits_CleanupQueue___TempEffectQueuePolicy_DoNothingCleanupPolicy_A0x02971ddc__TempEffectProcessPolicy_DoNothingPostCleanupPolicy__BSTSingletonSDMOpStaticBuffer_CleanupQueue___TempEffectQueuePolicy_DoNothingCleanupPolicy_A0x02971ddc__TempEffectProcessPolicy_DoNothingPostCleanupPolicy___);
            checked.rtti(
                ".?AU?$BSTSingletonSDMBase@U?$BSTSDMTraits@V?$CleanupQueue@UBaseObjectQueuePolicy@?A0x488c7b61@@VFormPointerCleanupPolicy@2@VDoNothingProcessPolicy@@"
                "VDoNothingPostCleanupPolicy@@@@U?$BSTSingletonSDMOpStaticBuffer@V?$CleanupQueue@UBaseObjectQueuePolicy@?A0x488c7b61@@VFormPointerCleanupPolicy@2@"
                "VDoNothingProcessPolicy@@VDoNothingPostCleanupPolicy@@@@@@@@@@",
                RE::RTTI::
                    BSTSingletonSDMBase_BSTSDMTraits_CleanupQueue___BaseObjectQueuePolicy_A0x02971ddc__FormPointerCleanupPolicy_DoNothingProcessPolicy_DoNothingPostCleanupPolicy__BSTSingletonSDMOpStaticBuffer_CleanupQueue___BaseObjectQueuePolicy_A0x02971ddc__FormPointerCleanupPolicy_DoNothingProcessPolicy_DoNothingPostCleanupPolicy____);
            checked.rtti(
                ".?AU?$BSTSingletonSDMBase@U?$BSTSDMTraits@V?$CleanupQueue@UMovieResourceQueuePolicy@?A0x488c7b61@@VMovieResourceCleanupPolicy@2@VDoNothingProcessPolicy@@"
                "VQueuePostCleanupPolicy@2@@@U?$BSTSingletonSDMOpStaticBuffer@V?$CleanupQueue@UMovieResourceQueuePolicy@?A0x488c7b61@@VMovieResourceCleanupPolicy@2@"
                "VDoNothingProcessPolicy@@VQueuePostCleanupPolicy@2@@@@@@@@@",
                RE::RTTI::
                    BSTSingletonSDMBase_BSTSDMTraits_CleanupQueue___MovieResourceQueuePolicy_A0x02971ddc__MovieResourceCleanupPolicy_DoNothingProcessPolicy_A0x02971ddc__QueuePostCleanupPolicy__BSTSingletonSDMOpStaticBuffer_CleanupQueue___MovieResourceQueuePolicy_A0x02971ddc__MovieResourceCleanupPolicy_DoNothingProcessPolicy_A0x02971ddc__QueuePostCleanupPolicy____);
            checked.rtti(
                ".?AU?$BSTSingletonSDMBase@U?$BSTSDMTraits@V?$CleanupQueue@UMuzzleFlashQueuePolicy@?A0x488c7b61@@VPointerCleanupPolicy@2@VDoNothingProcessPolicy@@"
                "VDoNothingPostCleanupPolicy@@@@U?$BSTSingletonSDMOpStaticBuffer@V?$CleanupQueue@UMuzzleFlashQueuePolicy@?A0x488c7b61@@VPointerCleanupPolicy@2@"
                "VDoNothingProcessPolicy@@VDoNothingPostCleanupPolicy@@@@@@@@@@",
                RE::RTTI::
                    BSTSingletonSDMBase_BSTSDMTraits_CleanupQueue___MuzzleFlashQueuePolicy_A0x02971ddc__PointerCleanupPolicy_DoNothingProcessPolicy_DoNothingPostCleanupPolicy__BSTSingletonSDMOpStaticBuffer_CleanupQueue___MuzzleFlashQueuePolicy_A0x02971ddc__PointerCleanupPolicy_DoNothingProcessPolicy_DoNothingPostCleanupPolicy____);
            checked.rtti(
                ".?AU?$BSTSingletonSDMBase@U?$BSTSDMTraits@V?$CleanupQueue@UReferenceQueuePolicy@?A0x488c7b61@@VReferenceHandleCleanupPolicy@2@VReferenceHandleProcessPolicy@2@"
                "VQueuePostCleanupPolicy@2@@@U?$BSTSingletonSDMOpStaticBuffer@V?$CleanupQueue@UReferenceQueuePolicy@?A0x488c7b61@@VReferenceHandleCleanupPolicy@2@"
                "VReferenceHandleProcessPolicy@2@VQueuePostCleanupPolicy@2@@@@@@@@@",
                RE::RTTI::
                    BSTSingletonSDMBase_BSTSDMTraits_CleanupQueue___ReferenceQueuePolicy_A0x02971ddc__ReferenceHandleCleanupPolicy_A0x02971ddc__ReferenceHandleProcessPolicy_A0x02971ddc__QueuePostCleanupPolicy__BSTSingletonSDMOpStaticBuffer_CleanupQueue___ReferenceQueuePolicy_A0x02971ddc__ReferenceHandleCleanupPolicy_A0x02971ddc__ReferenceHandleProcessPolicy_A0x02971ddc__QueuePostCleanupPolicy____);
            checked.rtti(
                ".?AU?$BSTSingletonSDMBase@U?$BSTSDMTraits@V?$CleanupQueue@UTempEffectQueuePolicy@?A0x488c7b61@@VDoNothingCleanupPolicy@@VTempEffectProcessPolicy@2@"
                "VDoNothingPostCleanupPolicy@@@@U?$BSTSingletonSDMOpStaticBuffer@V?$CleanupQueue@UTempEffectQueuePolicy@?A0x488c7b61@@VDoNothingCleanupPolicy@@"
                "VTempEffectProcessPolicy@2@VDoNothingPostCleanupPolicy@@@@@@@@@@",
                RE::RTTI::
                    BSTSingletonSDMBase_BSTSDMTraits_CleanupQueue___TempEffectQueuePolicy_DoNothingCleanupPolicy_A0x02971ddc__TempEffectProcessPolicy_DoNothingPostCleanupPolicy__BSTSingletonSDMOpStaticBuffer_CleanupQueue___TempEffectQueuePolicy_DoNothingCleanupPolicy_A0x02971ddc__TempEffectProcessPolicy_DoNothingPostCleanupPolicy____);
            checked.rtti(
                ".?AU?$BSTSingletonSDMOpStaticBuffer@V?$CleanupQueue@UBaseObjectQueuePolicy@?A0x488c7b61@@VFormPointerCleanupPolicy@2@VDoNothingProcessPolicy@@"
                "VDoNothingPostCleanupPolicy@@@@@@",
                RE::RTTI::
                    BSTSingletonSDMOpStaticBuffer_CleanupQueue___BaseObjectQueuePolicy_A0x02971ddc__FormPointerCleanupPolicy_DoNothingProcessPolicy_DoNothingPostCleanupPolicy__);
            checked.rtti(
                ".?AU?$BSTSingletonSDMOpStaticBuffer@V?$CleanupQueue@UMovieResourceQueuePolicy@?A0x488c7b61@@VMovieResourceCleanupPolicy@2@VDoNothingProcessPolicy@@"
                "VQueuePostCleanupPolicy@2@@@@@",
                RE::RTTI::
                    BSTSingletonSDMOpStaticBuffer_CleanupQueue___MovieResourceQueuePolicy_A0x02971ddc__MovieResourceCleanupPolicy_DoNothingProcessPolicy_A0x02971ddc__QueuePostCleanupPolicy__);
            checked.rtti(
                ".?AU?$BSTSingletonSDMOpStaticBuffer@V?$CleanupQueue@UMuzzleFlashQueuePolicy@?A0x488c7b61@@VPointerCleanupPolicy@2@VDoNothingProcessPolicy@@"
                "VDoNothingPostCleanupPolicy@@@@@@",
                RE::RTTI::
                    BSTSingletonSDMOpStaticBuffer_CleanupQueue___MuzzleFlashQueuePolicy_A0x02971ddc__PointerCleanupPolicy_DoNothingProcessPolicy_DoNothingPostCleanupPolicy__);
            checked.rtti(
                ".?AU?$BSTSingletonSDMOpStaticBuffer@V?$CleanupQueue@UReferenceQueuePolicy@?A0x488c7b61@@VReferenceHandleCleanupPolicy@2@VReferenceHandleProcessPolicy@2@"
                "VQueuePostCleanupPolicy@2@@@@@",
                RE::RTTI::
                    BSTSingletonSDMOpStaticBuffer_CleanupQueue___ReferenceQueuePolicy_A0x02971ddc__ReferenceHandleCleanupPolicy_A0x02971ddc__ReferenceHandleProcessPolicy_A0x02971ddc__QueuePostCleanupPolicy__);
            checked.rtti(
                ".?AU?$BSTSingletonSDMOpStaticBuffer@V?$CleanupQueue@UTempEffectQueuePolicy@?A0x488c7b61@@VDoNothingCleanupPolicy@@VTempEffectProcessPolicy@2@"
                "VDoNothingPostCleanupPolicy@@@@@@",
                RE::RTTI::
                    BSTSingletonSDMOpStaticBuffer_CleanupQueue___TempEffectQueuePolicy_DoNothingCleanupPolicy_A0x02971ddc__TempEffectProcessPolicy_DoNothingPostCleanupPolicy__);
            checked.rtti(
                ".?AU?$BSTSingletonSDM@V?$CleanupQueue@UBaseObjectQueuePolicy@?A0x488c7b61@@VFormPointerCleanupPolicy@2@VDoNothingProcessPolicy@@VDoNothingPostCleanupPolicy@@@@"
                "UBSTSingletonSDMOpStaticBuffer@@@@",
                RE::RTTI::
                    BSTSingletonSDM_CleanupQueue___BaseObjectQueuePolicy_A0x02971ddc__FormPointerCleanupPolicy_DoNothingProcessPolicy_DoNothingPostCleanupPolicy__BSTSingletonSDMOpStaticBuffer_);
            checked.rtti(
                ".?AU?$BSTSingletonSDM@V?$CleanupQueue@UMovieResourceQueuePolicy@?A0x488c7b61@@VMovieResourceCleanupPolicy@2@VDoNothingProcessPolicy@@VQueuePostCleanupPolicy@2@@@"
                "UBSTSingletonSDMOpStaticBuffer@@@@",
                RE::RTTI::
                    BSTSingletonSDM_CleanupQueue___MovieResourceQueuePolicy_A0x02971ddc__MovieResourceCleanupPolicy_DoNothingProcessPolicy_A0x02971ddc__QueuePostCleanupPolicy__BSTSingletonSDMOpStaticBuffer_);
            checked.rtti(
                ".?AU?$BSTSingletonSDM@V?$CleanupQueue@UMuzzleFlashQueuePolicy@?A0x488c7b61@@VPointerCleanupPolicy@2@VDoNothingProcessPolicy@@VDoNothingPostCleanupPolicy@@@@"
                "UBSTSingletonSDMOpStaticBuffer@@@@",
                RE::RTTI::
                    BSTSingletonSDM_CleanupQueue___MuzzleFlashQueuePolicy_A0x02971ddc__PointerCleanupPolicy_DoNothingProcessPolicy_DoNothingPostCleanupPolicy__BSTSingletonSDMOpStaticBuffer_);
            checked.rtti(
                ".?AU?$BSTSingletonSDM@V?$CleanupQueue@UReferenceQueuePolicy@?A0x488c7b61@@VReferenceHandleCleanupPolicy@2@VReferenceHandleProcessPolicy@2@VQueuePostCleanupPolicy@"
                "2@@@UBSTSingletonSDMOpStaticBuffer@@@@",
                RE::RTTI::
                    BSTSingletonSDM_CleanupQueue___ReferenceQueuePolicy_A0x02971ddc__ReferenceHandleCleanupPolicy_A0x02971ddc__ReferenceHandleProcessPolicy_A0x02971ddc__QueuePostCleanupPolicy__BSTSingletonSDMOpStaticBuffer_);
            checked.rtti(
                ".?AU?$BSTSingletonSDM@V?$CleanupQueue@UTempEffectQueuePolicy@?A0x488c7b61@@VDoNothingCleanupPolicy@@VTempEffectProcessPolicy@2@VDoNothingPostCleanupPolicy@@@@"
                "UBSTSingletonSDMOpStaticBuffer@@@@",
                RE::RTTI::
                    BSTSingletonSDM_CleanupQueue___TempEffectQueuePolicy_DoNothingCleanupPolicy_A0x02971ddc__TempEffectProcessPolicy_DoNothingPostCleanupPolicy__BSTSingletonSDMOpStaticBuffer_);
            checked.rtti(".?AV?$CleanupQueue@UBaseObjectQueuePolicy@?A0x488c7b61@@VFormPointerCleanupPolicy@2@VDoNothingProcessPolicy@@VDoNothingPostCleanupPolicy@@@@",
                RE::RTTI::CleanupQueue___BaseObjectQueuePolicy_A0x02971ddc__FormPointerCleanupPolicy_DoNothingProcessPolicy_DoNothingPostCleanupPolicy_);
            checked.rtti(".?AV?$CleanupQueue@UMovieResourceQueuePolicy@?A0x488c7b61@@VMovieResourceCleanupPolicy@2@VDoNothingProcessPolicy@@VQueuePostCleanupPolicy@2@@@",
                RE::RTTI::CleanupQueue___MovieResourceQueuePolicy_A0x02971ddc__MovieResourceCleanupPolicy_DoNothingProcessPolicy_A0x02971ddc__QueuePostCleanupPolicy_);
            checked.rtti(".?AV?$CleanupQueue@UMuzzleFlashQueuePolicy@?A0x488c7b61@@VPointerCleanupPolicy@2@VDoNothingProcessPolicy@@VDoNothingPostCleanupPolicy@@@@",
                RE::RTTI::CleanupQueue___MuzzleFlashQueuePolicy_A0x02971ddc__PointerCleanupPolicy_DoNothingProcessPolicy_DoNothingPostCleanupPolicy_);
            checked.rtti(".?AV?$CleanupQueue@UReferenceQueuePolicy@?A0x488c7b61@@VReferenceHandleCleanupPolicy@2@VReferenceHandleProcessPolicy@2@VQueuePostCleanupPolicy@2@@@",
                RE::RTTI::
                    CleanupQueue___ReferenceQueuePolicy_A0x02971ddc__ReferenceHandleCleanupPolicy_A0x02971ddc__ReferenceHandleProcessPolicy_A0x02971ddc__QueuePostCleanupPolicy_);
            checked.rtti(".?AV?$CleanupQueue@UTempEffectQueuePolicy@?A0x488c7b61@@VDoNothingCleanupPolicy@@VTempEffectProcessPolicy@2@VDoNothingPostCleanupPolicy@@@@",
                RE::RTTI::CleanupQueue___TempEffectQueuePolicy_DoNothingCleanupPolicy_A0x02971ddc__TempEffectProcessPolicy_DoNothingPostCleanupPolicy_);
            checked.rtti(
                ".?AV?$StoryEventArguments@VFormStoryEventArgConverter@?A0xd380b852@GameScript@@VEmptyStoryEventArgConverter@23@V423@V423@V423@V423@@?A0xd380b852@GameScript@@",
                RE::RTTI::
                    GameScript____StoryEventArguments_GameScript____FormStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_);
            checked.rtti(
                ".?AV?$StoryEventArguments@VKeywordStoryEventArgConverter@?A0xd380b852@GameScript@@VLocationStoryEventArgConverter@23@VRefStoryEventArgConverter@23@V523@"
                "VUIntStoryEventArgConverter@23@V623@@?A0xd380b852@GameScript@@",
                RE::RTTI::
                    GameScript____StoryEventArguments_GameScript____KeywordStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_);
            checked.rtti(
                ".?AV?$StoryEventArguments@VLocationStoryEventArgConverter@?A0xd380b852@GameScript@@VEmptyStoryEventArgConverter@23@V423@V423@V423@V423@@?A0xd380b852@GameScript@@",
                RE::RTTI::
                    GameScript____StoryEventArguments_GameScript____LocationStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_);
            checked.rtti(
                ".?AV?$StoryEventArguments@VLocationStoryEventArgConverter@?A0xd380b852@GameScript@@VFormStoryEventArgConverter@23@VEmptyStoryEventArgConverter@23@V523@V523@V523@@"
                "?A0xd380b852@GameScript@@",
                RE::RTTI::
                    GameScript____StoryEventArguments_GameScript____LocationStoryEventArgConverter_GameScript__A0x3f7f3736__FormStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_);
            checked.rtti(
                ".?AV?$StoryEventArguments@VLocationStoryEventArgConverter@?A0xd380b852@GameScript@@VFormStoryEventArgConverter@23@VUIntStoryEventArgConverter@23@V523@"
                "VEmptyStoryEventArgConverter@23@V623@@?A0xd380b852@GameScript@@",
                RE::RTTI::
                    GameScript____StoryEventArguments_GameScript____LocationStoryEventArgConverter_GameScript__A0x3f7f3736__FormStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_);
            checked.rtti(
                ".?AV?$StoryEventArguments@VLocationStoryEventArgConverter@?A0xd380b852@GameScript@@VRefStoryEventArgConverter@23@VEmptyStoryEventArgConverter@23@V523@V523@V523@@?"
                "A0xd380b852@GameScript@@",
                RE::RTTI::
                    GameScript____StoryEventArguments_GameScript____LocationStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_);
            checked.rtti(
                ".?AV?$StoryEventArguments@VLocationStoryEventArgConverter@?A0xd380b852@GameScript@@VRefStoryEventArgConverter@23@V423@VEmptyStoryEventArgConverter@23@V523@V523@@?"
                "A0xd380b852@GameScript@@",
                RE::RTTI::
                    GameScript____StoryEventArguments_GameScript____LocationStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_);
            checked.rtti(
                ".?AV?$StoryEventArguments@VRefStoryEventArgConverter@?A0xd380b852@GameScript@@VBoolStoryEventArgConverter@23@VEmptyStoryEventArgConverter@23@V523@V523@V523@@?"
                "A0xd380b852@GameScript@@",
                RE::RTTI::
                    GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__BoolStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_);
            checked.rtti(
                ".?AV?$StoryEventArguments@VRefStoryEventArgConverter@?A0xd380b852@GameScript@@VEmptyStoryEventArgConverter@23@V423@V423@V423@V423@@?A0xd380b852@GameScript@@",
                RE::RTTI::
                    GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_);
            checked.rtti(
                ".?AV?$StoryEventArguments@VRefStoryEventArgConverter@?A0xd380b852@GameScript@@VFormStoryEventArgConverter@23@VEmptyStoryEventArgConverter@23@V523@V523@V523@@?"
                "A0xd380b852@GameScript@@",
                RE::RTTI::
                    GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__FormStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_);
            checked.rtti(
                ".?AV?$StoryEventArguments@VRefStoryEventArgConverter@?A0xd380b852@GameScript@@VFormStoryEventArgConverter@23@VLocationStoryEventArgConverter@23@"
                "VUIntStoryEventArgConverter@23@VEmptyStoryEventArgConverter@23@V723@@?A0xd380b852@GameScript@@",
                RE::RTTI::
                    GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__FormStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_);
            checked.rtti(
                ".?AV?$StoryEventArguments@VRefStoryEventArgConverter@?A0xd380b852@GameScript@@VLocationStoryEventArgConverter@23@VEmptyStoryEventArgConverter@23@V523@V523@V523@@?"
                "A0xd380b852@GameScript@@",
                RE::RTTI::
                    GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_);
            checked.rtti(
                ".?AV?$StoryEventArguments@VRefStoryEventArgConverter@?A0xd380b852@GameScript@@VLocationStoryEventArgConverter@23@VFormStoryEventArgConverter@23@"
                "VEmptyStoryEventArgConverter@23@V623@V623@@?A0xd380b852@GameScript@@",
                RE::RTTI::
                    GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__FormStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_);
            checked.rtti(
                ".?AV?$StoryEventArguments@VRefStoryEventArgConverter@?A0xd380b852@GameScript@@VLocationStoryEventArgConverter@23@V423@VEmptyStoryEventArgConverter@23@V523@V523@@?"
                "A0xd380b852@GameScript@@",
                RE::RTTI::
                    GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_);
            checked.rtti(
                ".?AV?$StoryEventArguments@VRefStoryEventArgConverter@?A0xd380b852@GameScript@@V123@VEmptyStoryEventArgConverter@23@V423@V423@V423@@?A0xd380b852@GameScript@@",
                RE::RTTI::
                    GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_);
            checked.rtti(
                ".?AV?$StoryEventArguments@VRefStoryEventArgConverter@?A0xd380b852@GameScript@@V123@VFormStoryEventArgConverter@23@VUIntStoryEventArgConverter@23@"
                "VEmptyStoryEventArgConverter@23@V623@@?A0xd380b852@GameScript@@",
                RE::RTTI::
                    GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__FormStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_);
            checked.rtti(
                ".?AV?$StoryEventArguments@VRefStoryEventArgConverter@?A0xd380b852@GameScript@@V123@VFormStoryEventArgConverter@23@VUIntStoryEventArgConverter@23@V523@"
                "VEmptyStoryEventArgConverter@23@@?A0xd380b852@GameScript@@",
                RE::RTTI::
                    GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__FormStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_);
            checked.rtti(
                ".?AV?$StoryEventArguments@VRefStoryEventArgConverter@?A0xd380b852@GameScript@@V123@VLocationStoryEventArgConverter@23@VBoolStoryEventArgConverter@23@"
                "VEmptyStoryEventArgConverter@23@V623@@?A0xd380b852@GameScript@@",
                RE::RTTI::
                    GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__BoolStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_);
            checked.rtti(
                ".?AV?$StoryEventArguments@VRefStoryEventArgConverter@?A0xd380b852@GameScript@@V123@VLocationStoryEventArgConverter@23@VEmptyStoryEventArgConverter@23@V523@V523@@?"
                "A0xd380b852@GameScript@@",
                RE::RTTI::
                    GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_);
            checked.rtti(
                ".?AV?$StoryEventArguments@VRefStoryEventArgConverter@?A0xd380b852@GameScript@@V123@VLocationStoryEventArgConverter@23@VFormStoryEventArgConverter@23@"
                "VEmptyStoryEventArgConverter@23@V623@@?A0xd380b852@GameScript@@",
                RE::RTTI::
                    GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__FormStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_);
            checked.rtti(
                ".?AV?$StoryEventArguments@VRefStoryEventArgConverter@?A0xd380b852@GameScript@@V123@VLocationStoryEventArgConverter@23@VFormStoryEventArgConverter@23@"
                "VUIntStoryEventArgConverter@23@VEmptyStoryEventArgConverter@23@@?A0xd380b852@GameScript@@",
                RE::RTTI::
                    GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__FormStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_);
            checked.rtti(
                ".?AV?$StoryEventArguments@VRefStoryEventArgConverter@?A0xd380b852@GameScript@@V123@VLocationStoryEventArgConverter@23@VUIntStoryEventArgConverter@23@"
                "VEmptyStoryEventArgConverter@23@V623@@?A0xd380b852@GameScript@@",
                RE::RTTI::
                    GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_);
            checked.rtti(
                ".?AV?$StoryEventArguments@VRefStoryEventArgConverter@?A0xd380b852@GameScript@@V123@VLocationStoryEventArgConverter@23@VUIntStoryEventArgConverter@23@V523@"
                "VEmptyStoryEventArgConverter@23@@?A0xd380b852@GameScript@@",
                RE::RTTI::
                    GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_);
            checked.rtti(
                ".?AV?$StoryEventArguments@VRefStoryEventArgConverter@?A0xd380b852@GameScript@@V123@VUIntStoryEventArgConverter@23@V423@VEmptyStoryEventArgConverter@23@V523@@?"
                "A0xd380b852@GameScript@@",
                RE::RTTI::
                    GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_);
            checked.rtti(
                ".?AV?$StoryEventArguments@VRefStoryEventArgConverter@?A0xd380b852@GameScript@@VUIntStoryEventArgConverter@23@VEmptyStoryEventArgConverter@23@V523@V523@V523@@?"
                "A0xd380b852@GameScript@@",
                RE::RTTI::
                    GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_);
            checked.rtti(
                ".?AV?$StoryEventArguments@VUIntStoryEventArgConverter@?A0xd380b852@GameScript@@VEmptyStoryEventArgConverter@23@V423@V423@V423@V423@@?A0xd380b852@GameScript@@",
                RE::RTTI::
                    GameScript____StoryEventArguments_GameScript____UIntStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_);
            checked.rtti(
                ".?AV?$AutoRegisterFactory@VBShkbAnimationGraphLoadScrapper@?A0x3f3e719d@@V?$BSTFactoryManager@VBSFixedString@@VBSAnimationGraphLoadScrapper@@$"
                "01VBSTSingletonImplicit@@@@@@",
                RE::RTTI::AutoRegisterFactory___BShkbAnimationGraphLoadScrapper_BSTFactoryManager_BSFixedString_BSAnimationGraphLoadScrapper_2_BSTSingletonImplicit__);
            checked.rtti(".?AVBSBatchRenderer@@", RE::RTTI::BSBatchRenderer);
            checked.rtti(".?AU?$BSTArrayAllocatorFunctor@V?$BSTSmallArrayHeapAllocator@$0KI@@@@@", RE::RTTI::BSTArrayAllocatorFunctor_BSTSmallArrayHeapAllocator_168__);
            checked.rtti(".?AU?$BSTArrayAllocatorFunctor@VPinnedArrayAllocator@NVFlex@@@@", RE::RTTI::BSTArrayAllocatorFunctor_NVFlex__PinnedArrayAllocator_);
            checked.rtti(".?AV?$BSTEventSink@VProjectileBeginUpdateEvent@@@@", RE::RTTI::BSTEventSink_ProjectileBeginUpdateEvent_);
            checked.rtti(".?AU?$BSTSDMTraits@VMultiActivateManager@@U?$BSTSingletonSDMOpStaticBuffer@VMultiActivateManager@@@@@@",
                RE::RTTI::BSTSDMTraits_MultiActivateManager_BSTSingletonSDMOpStaticBuffer_MultiActivateManager__);
            checked.rtti(".?AU?$BSTSDMTraits@VDebrisInstanceManager@NVFlex@@U?$SingletonSDMOpShared@VDebrisInstanceManager@NVFlex@@@2@@@",
                RE::RTTI::BSTSDMTraits_NVFlex__DebrisInstanceManager_NVFlex__SingletonSDMOpShared_NVFlex__DebrisInstanceManager__);
            checked.rtti(".?AU?$BSTSingletonSDMBase@U?$BSTSDMTraits@VMultiActivateManager@@U?$BSTSingletonSDMOpStaticBuffer@VMultiActivateManager@@@@@@@@",
                RE::RTTI::BSTSingletonSDMBase_BSTSDMTraits_MultiActivateManager_BSTSingletonSDMOpStaticBuffer_MultiActivateManager___);
            checked.rtti(".?AU?$BSTSingletonSDMBase@U?$BSTSDMTraits@VDebrisInstanceManager@NVFlex@@U?$SingletonSDMOpShared@VDebrisInstanceManager@NVFlex@@@2@@@@@",
                RE::RTTI::BSTSingletonSDMBase_BSTSDMTraits_NVFlex__DebrisInstanceManager_NVFlex__SingletonSDMOpShared_NVFlex__DebrisInstanceManager___);
            checked.rtti(".?AU?$BSTSingletonSDMOpStaticBuffer@VMultiActivateManager@@@@", RE::RTTI::BSTSingletonSDMOpStaticBuffer_MultiActivateManager_);
            checked.rtti(".?AU?$BSTSingletonSDM@VMultiActivateManager@@UBSTSingletonSDMOpStaticBuffer@@@@",
                RE::RTTI::BSTSingletonSDM_MultiActivateManager_BSTSingletonSDMOpStaticBuffer_);
            checked.rtti(".?AU?$BSTSingletonSDM@VDebrisInstanceManager@NVFlex@@USingletonSDMOpShared@2@@@",
                RE::RTTI::BSTSingletonSDM_NVFlex__DebrisInstanceManager_NVFlex__SingletonSDMOpShared_);
            checked.rtti(".?AUAsyncModRequest@ModManager@@", RE::RTTI::ModManager__AsyncModRequest);
            checked.rtti(".?AUCategorySearchRequest@ModManager@@", RE::RTTI::ModManager__CategorySearchRequest);
            checked.rtti(".?AUCloseModManager_ConfirmCallback@ModManager@@", RE::RTTI::ModManager__CloseModManager_ConfirmCallback);
            checked.rtti(".?AUDeleteAllMods_ConfirmCallback@ModManager@@", RE::RTTI::ModManager__DeleteAllMods_ConfirmCallback);
            checked.rtti(".?AUDeleteLibraryMod_ConfirmCallback@ModManager@@", RE::RTTI::ModManager__DeleteLibraryMod_ConfirmCallback);
            checked.rtti(".?AUDeleteMod_ConfirmCallback@ModManager@@", RE::RTTI::ModManager__DeleteMod_ConfirmCallback);
            checked.rtti(".?AUDownloadImageRequest@ModManager@@", RE::RTTI::ModManager__DownloadImageRequest);
            checked.rtti(".?AUDownloadModRequest@ModManager@@", RE::RTTI::ModManager__DownloadModRequest);
            checked.rtti(".?AUGetDependencyRequest@ModManager@@", RE::RTTI::ModManager__GetDependencyRequest);
            checked.rtti(".?AUGetDetailsRequest@ModManager@@", RE::RTTI::ModManager__GetDetailsRequest);
            checked.rtti(".?AUGetIntRequest@ModManager@@", RE::RTTI::ModManager__GetIntRequest);
            checked.rtti(".?AUModsChanged_ConfirmResetCallback@ModManager@@", RE::RTTI::ModManager__ModsChanged_ConfirmResetCallback);
            checked.rtti(".?AUReportMod_CategoryCallback@ModManager@@", RE::RTTI::ModManager__ReportMod_CategoryCallback);
            checked.rtti(".?AUReportMod_ConfirmCallback@ModManager@@", RE::RTTI::ModManager__ReportMod_ConfirmCallback);
            checked.rtti(".?AUSavedGFxValueRequest@ModManager@@", RE::RTTI::ModManager__SavedGFxValueRequest);
            checked.rtti(".?AUStringStringRequest@ModManager@@", RE::RTTI::ModManager__StringStringRequest);
            checked.rtti(".?AU?$SingletonSDMOpShared@VDebrisInstanceManager@NVFlex@@@NVFlex@@", RE::RTTI::NVFlex__SingletonSDMOpShared_NVFlex__DebrisInstanceManager_);
            checked.rtti(".?AVNiAlphaAccumulator@@", RE::RTTI::NiAlphaAccumulator);
            checked.rtti(".?AVNiBackToFrontAccumulator@@", RE::RTTI::NiBackToFrontAccumulator);
            checked.rtti(".?AV?$Callback@Uvoid_t@bnet_std@@VHttpResponseInfo@bnet@@@bnet@@", RE::RTTI::bnet__Callback_bnet_std__void_t_bnet__HttpResponseInfo_);
            checked.rtti(".?AVbad_weak_ptr@std@@", RE::RTTI::std__bad_weak_ptr);
            checked.rtti(".?AV?$basic_filebuf@DU?$char_traits@D@std@@@std@@", RE::RTTI::std__basic_filebuf_char_std__char_traits_char__);
            checked.rtti(".?AV?$basic_ofstream@DU?$char_traits@D@std@@@std@@", RE::RTTI::std__basic_ofstream_char_std__char_traits_char__);
            checked.rtti(".P6AXW4BNetResult@BSPlatform@@_KAEBUBSExternalServerStatusInfo@1@@Z",
                RE::RTTI::void___BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSExternalServerStatusInfoconst_);
            checked.rtti(".P6AXW4BNetResult@BSPlatform@@_KH@Z", RE::RTTI::void___BSPlatform__BNetResult_unsigned__int64_int_);
            const int expectedWithout = REL::Module::IsVR() ? VR_LACKS : 0;
            ctx.note("rtti", std::to_string(checked.rttis));
            ctx.note("no ID on this runtime", std::to_string(checked.withoutId));
            if (!checked.problem.empty()) {
                return Step::fail(checked.problem);
            }
            if (checked.withoutId != expectedWithout) {
                return Step::fail(std::format("{} entries have no address here, not {}", checked.withoutId, expectedWithout));
            }
            return Step::pass(std::format("{} type descriptors are their class's; {} entries this runtime lacks", checked.rttis, checked.withoutId));
        }
    }

    // the 93 RTTI entries fixed in round 13, each through the running game's type descriptor
    REBENCH_PROBE("R13", "rtti93-ids", Safety::Safe,
        {
            .kind = Kind::Read,
            .frameBudget = 10,
            .description = "The 93 RTTI entries whose VR ID the VR Address Library lacks: each is its class's type descriptor (37 are 0 on VR)",
        },
        [](Context& ctx) -> Step {
            return checkTables(ctx);
        });
}
