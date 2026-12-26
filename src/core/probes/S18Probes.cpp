// Slice S18: the 1.11.x-only entries of RE/RTTI_IDs.h and RE/VTABLE_IDs.h against the running game's own RTTI.
// The table below is generated from the same exes the static check read.

#include <cctype>

#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

#include "REL/Guarded.h"

namespace
{
    using re_bench::probe::Context;
    using re_bench::probe::Step;

    // MSVC's TypeDescriptor: the type_info vtable pointer, a spare pointer, then the decorated name
    constexpr std::uintptr_t TYPE_DESCRIPTOR_NAME_OFFSET = 0x10;
    // as many characters of a name as rttiName reads, so both kinds of entry hash the same text
    constexpr std::size_t MAX_NAME = 511;
    constexpr std::size_t ENTRIES_PER_STEP = 150;

    /**
     * An entry's IDs: an array of REL::RelocationIDs, or one REL::VariantID (an RTTI entry with VR's offset, where VR's
     * Address Library has no row for it). `number` is the ID, or the offset for a VariantID; 0 when this runtime has none.
     */
    struct Ids
    {
        constexpr Ids(const REL::RelocationID* a_ids) noexcept
            : relocation(a_ids)
        {}

        constexpr Ids(const REL::VariantID* a_id) noexcept
            : variant(a_id)
        {}

        std::uint64_t number(const std::size_t a_index) const
        {
            return relocation ? relocation[a_index].id() : variant->offset();
        }

        std::uintptr_t address(const std::size_t a_index) const
        {
            return relocation ? relocation[a_index].address() : variant->address();
        }

        const REL::RelocationID* relocation = nullptr;
        const REL::VariantID* variant = nullptr;
    };

    /**
     * One table entry: its IDs, whether it is an RTTI entry (a type descriptor) or a vtable array, whether VR's
     * Address Library lacks its ID, and the FNV-1a hash of the decorated name it must have: on 1.10.984 a lambda's
     * name can carry another hash than on the other runtimes.
     */
    struct Entry
    {
        std::string_view name;
        Ids ids;
        std::size_t count;
        bool rtti;
        bool noVrId;
        std::uint64_t expected;
        std::uint64_t expected984;
    };

    const Entry
        ENTRIES[] = {
            { "ArrowScroller", &RE::RTTI::ArrowScroller, 1, true, false, 0x4C36E29374D94ECC, 0x4C36E29374D94ECC },
            { "BNETSystem__ConfirmResetCallback", &RE::RTTI::BNETSystem__ConfirmResetCallback, 1, true, false, 0xE359F3A02FAD492C, 0xE359F3A02FAD492C },
            { "BSInputEnableManager__DebugNameFunctor__lambda_f6cd6ece405e8e9125f3eafb02b3651f__",
                &RE::RTTI::BSInputEnableManager__DebugNameFunctor__lambda_f6cd6ece405e8e9125f3eafb02b3651f__,
                1,
                true,
                false,
                0xD565F492851AD30E,
                0x2300A1B5492025FD },
            { "BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BNetStreamStatus_unsignedchar_unsigned__int64___",
                &RE::RTTI::BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BNetStreamStatus_unsignedchar_unsigned__int64___,
                1,
                true,
                false,
                0xD70951EAD3B1B087,
                0xD70951EAD3B1B087 },
            { "BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSContentId___",
                &RE::RTTI::BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSContentId___,
                1,
                true,
                false,
                0x744F07F88C9B69D8,
                0x744F07F88C9B69D8 },
            { "BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSUserContentCollectionconst___",
                &RE::RTTI::BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSUserContentCollectionconst___,
                1,
                true,
                false,
                0x891F5BB8D7B95924,
                0x891F5BB8D7B95924 },
            { "BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSUserContentconst___",
                &RE::RTTI::BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSUserContentconst___,
                1,
                true,
                false,
                0x3CACFA7122717F04,
                0x3CACFA7122717F04 },
            { "BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSEntitlement_BSTArrayHeapAllocator_const___",
                &RE::RTTI::BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSEntitlement_BSTArrayHeapAllocator_const___,
                1,
                true,
                false,
                0xBBBDFAF3647736D5,
                0xBBBDFAF3647736D5 },
            { "BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSLegalDocument_BSTArrayHeapAllocator_const___",
                &RE::RTTI::BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSLegalDocument_BSTArrayHeapAllocator_const___,
                1,
                true,
                false,
                0x0B1406F891DE4896,
                0x0B1406F891DE4896 },
            { "BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContentCollection_BSTArrayHeapAllocator_const___",
                &RE::RTTI::
                    BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContentCollection_BSTArrayHeapAllocator_const___,
                1,
                true,
                false,
                0x20D7405C20229012,
                0x20D7405C20229012 },
            { "BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const___",
                &RE::RTTI::BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const___,
                1,
                true,
                false,
                0x8FBB877BD248124A,
                0x8FBB877BD248124A },
            { "BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__ContentIdResolution_BSTArrayHeapAllocator_const___",
                &RE::RTTI::
                    BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__ContentIdResolution_BSTArrayHeapAllocator_const___,
                1,
                true,
                false,
                0xD72788377C0033CE,
                0xD72788377C0033CE },
            { "BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64___",
                &RE::RTTI::BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64___,
                1,
                true,
                false,
                0x71899E19866D0675,
                0x71899E19866D0675 },
            { "BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_bool___",
                &RE::RTTI::BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_bool___,
                1,
                true,
                false,
                0x3DC892953CE4EBEE,
                0x3DC892953CE4EBEE },
            { "BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_charconst___",
                &RE::RTTI::BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_charconst___,
                1,
                true,
                false,
                0x0EBC3921C6E5505E,
                0x0EBC3921C6E5505E },
            { "BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_charconst_charconst___",
                &RE::RTTI::BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_charconst_charconst___,
                1,
                true,
                false,
                0x32E1F625A430EA36,
                0x32E1F625A430EA36 },
            { "BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_int___",
                &RE::RTTI::BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_int___,
                1,
                true,
                false,
                0x0CD42FFEBAEFA59D,
                0x0CD42FFEBAEFA59D },
            { "BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_std__shared_ptr_void__unsigned__int64___",
                &RE::RTTI::BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_std__shared_ptr_void__unsigned__int64___,
                1,
                true,
                false,
                0x0957619E6FDBA6B8,
                0x0957619E6FDBA6B8 },
            { "BSPlatform__BSBNETFile__marketplaceDownload", &RE::RTTI::BSPlatform__BSBNETFile__marketplaceDownload, 1, true, false, 0xED88340DF37B8C5C, 0xED88340DF37B8C5C },
            { "BSPlatform__BSBNETFile__marketplaceDownload__marketplaceModDownload__marketplaceDownloadRequest",
                &RE::RTTI::BSPlatform__BSBNETFile__marketplaceDownload__marketplaceModDownload__marketplaceDownloadRequest,
                1,
                true,
                false,
                0x6E9C2E9EE207C0CD,
                0x6E9C2E9EE207C0CD },
            { "BSPlatform__BSBNETFile__marketplaceDownload__marketplaceModStream__marketplaceStreamRequest",
                &RE::RTTI::BSPlatform__BSBNETFile__marketplaceDownload__marketplaceModStream__marketplaceStreamRequest,
                1,
                true,
                false,
                0x558F98F18B14CE65,
                0x558F98F18B14CE65 },
            { "BSPlatform__BSBNETImage", &RE::RTTI::BSPlatform__BSBNETImage, 1, true, false, 0xE3FFA110440B43C0, 0xE3FFA110440B43C0 },
            { "BSPlatform__BSMarketplaceImage", &RE::RTTI::BSPlatform__BSMarketplaceImage, 1, true, false, 0xA7BE2A38ADFDA2E2, 0xA7BE2A38ADFDA2E2 },
            { "BSPlatform__BSMarketplaceUploader", &RE::RTTI::BSPlatform__BSMarketplaceUploader, 1, true, false, 0xC3D5DA8A07D869F5, 0xC3D5DA8A07D869F5 },
            { "BSPlatform__BSUploadWithProgressRequest", &RE::RTTI::BSPlatform__BSUploadWithProgressRequest, 1, true, false, 0x5BED23D82A58D8F3, 0x5BED23D82A58D8F3 },
            { "BSPlatform__BSUserContent", &RE::RTTI::BSPlatform__BSUserContent, 1, true, false, 0xB51308BFB964903A, 0xB51308BFB964903A },
            { "BSPlatform__BSUserContentCollection", &RE::RTTI::BSPlatform__BSUserContentCollection, 1, true, false, 0xEE59C01228D35E2A, 0xEE59C01228D35E2A },
            { "BSPlatform__BSUserContentOperations", &RE::RTTI::BSPlatform__BSUserContentOperations, 1, true, false, 0xC09E0D43ABD895DC, 0xC09E0D43ABD895DC },
            { "BSPlatform__BSUserContentSearcherAgent", &RE::RTTI::BSPlatform__BSUserContentSearcherAgent, 1, true, false, 0x8456B0FD40E4F2D6, 0x8456B0FD40E4F2D6 },
            { "BSResource__ArchiveIDConverter", &RE::RTTI::BSResource__ArchiveIDConverter, 1, true, false, 0x31CB1049630CB62F, 0x31CB1049630CB62F },
            { "BSResource__IDToStringConverter", &RE::RTTI::BSResource__IDToStringConverter, 1, true, false, 0xC79EC37F505C9803, 0xC79EC37F505C9803 },
            { "BSScript__Internal__CachedErrorMessageImpl__lambda_10b40cb1b0f1280f7fc46679180ed3dc__",
                &RE::RTTI::BSScript__Internal__CachedErrorMessageImpl__lambda_10b40cb1b0f1280f7fc46679180ed3dc__,
                1,
                true,
                false,
                0xCFEB5C8434ABF386,
                0x359B18946D6DDC3F },
            { "BSScript__Internal__CachedErrorMessageImpl__lambda_11c144ce5dbf2dd35c03318179f5e31c__",
                &RE::RTTI::BSScript__Internal__CachedErrorMessageImpl__lambda_11c144ce5dbf2dd35c03318179f5e31c__,
                1,
                true,
                false,
                0x91509408F95CCC4F,
                0x0C5C7D43ED766DF5 },
            { "BSScript__Internal__CachedErrorMessageImpl__lambda_20a6b28613c5cca41403cd21ebcc7290__",
                &RE::RTTI::BSScript__Internal__CachedErrorMessageImpl__lambda_20a6b28613c5cca41403cd21ebcc7290__,
                1,
                true,
                false,
                0x74A47C8B3D3BB94F,
                0xA89453188765C9AE },
            { "BSScript__Internal__CachedErrorMessageImpl__lambda_2233f7897dd1a013ebc62b4222750e73__",
                &RE::RTTI::BSScript__Internal__CachedErrorMessageImpl__lambda_2233f7897dd1a013ebc62b4222750e73__,
                1,
                true,
                false,
                0x45A932942C357620,
                0x4E488FBFAE99BF02 },
            { "BSScript__Internal__CachedErrorMessageImpl__lambda_467f33920400e07f0f7e21f431d642f2__",
                &RE::RTTI::BSScript__Internal__CachedErrorMessageImpl__lambda_467f33920400e07f0f7e21f431d642f2__,
                1,
                true,
                false,
                0x4910D47AE0C4470F,
                0x912B02AC2C5312EB },
            { "BSScript__Internal__CachedErrorMessageImpl__lambda_494ad198433eab4672fea724684064a4__",
                &RE::RTTI::BSScript__Internal__CachedErrorMessageImpl__lambda_494ad198433eab4672fea724684064a4__,
                1,
                true,
                false,
                0xA2B9E1EFF5ADD471,
                0x83FA37F0D9501748 },
            { "BSScript__Internal__CachedErrorMessageImpl__lambda_533d3654304fca021a7e28551fd258a1__",
                &RE::RTTI::BSScript__Internal__CachedErrorMessageImpl__lambda_533d3654304fca021a7e28551fd258a1__,
                1,
                true,
                false,
                0xFE2F633290575B7E,
                0xE723069B0C92AAA5 },
            { "BSScript__Internal__CachedErrorMessageImpl__lambda_5659e34e02e168a613e114dd007a2a26__",
                &RE::RTTI::BSScript__Internal__CachedErrorMessageImpl__lambda_5659e34e02e168a613e114dd007a2a26__,
                1,
                true,
                false,
                0x8126C91081B1DE19,
                0x4A19C336386C857F },
            { "BSScript__Internal__CachedErrorMessageImpl__lambda_5d42655bd2711ac9bd1e21335a88aa52__",
                &RE::RTTI::BSScript__Internal__CachedErrorMessageImpl__lambda_5d42655bd2711ac9bd1e21335a88aa52__,
                1,
                true,
                false,
                0x831DD1506B152B09,
                0x95D4D1244686D28D },
            { "BSScript__Internal__CachedErrorMessageImpl__lambda_768822226d739a0c6e90abd4cf52d1ac__",
                &RE::RTTI::BSScript__Internal__CachedErrorMessageImpl__lambda_768822226d739a0c6e90abd4cf52d1ac__,
                1,
                true,
                false,
                0x0191A082F6F5EEFE,
                0x3F803309E26D6670 },
            { "BSScript__Internal__CachedErrorMessageImpl__lambda_7c2c43a9342eb8833cf4f1c35a618726__",
                &RE::RTTI::BSScript__Internal__CachedErrorMessageImpl__lambda_7c2c43a9342eb8833cf4f1c35a618726__,
                1,
                true,
                false,
                0xB183D5000CC73784,
                0x1FE5CD266D401CBA },
            { "BSScript__Internal__CachedErrorMessageImpl__lambda_7e8a3fb7f0498594e6aa8811435060ca__",
                &RE::RTTI::BSScript__Internal__CachedErrorMessageImpl__lambda_7e8a3fb7f0498594e6aa8811435060ca__,
                1,
                true,
                false,
                0x0634DEBBAAC5387B,
                0x5B930515BED9C269 },
            { "BSScript__Internal__CachedErrorMessageImpl__lambda_8b75fb7b8adf471b75c59bbbb29050d2__",
                &RE::RTTI::BSScript__Internal__CachedErrorMessageImpl__lambda_8b75fb7b8adf471b75c59bbbb29050d2__,
                1,
                true,
                false,
                0x801F12ABDAD056B9,
                0x73EA22482F9B9DD9 },
            { "BSScript__Internal__CachedErrorMessageImpl__lambda_9f3d910333d3588e512c83f5581ae725__",
                &RE::RTTI::BSScript__Internal__CachedErrorMessageImpl__lambda_9f3d910333d3588e512c83f5581ae725__,
                1,
                true,
                false,
                0xFCE486D611B1E8E5,
                0x875790E520094214 },
            { "BSScript__Internal__CachedErrorMessageImpl__lambda_a09774a8f4da69b318061704c0d756ca__",
                &RE::RTTI::BSScript__Internal__CachedErrorMessageImpl__lambda_a09774a8f4da69b318061704c0d756ca__,
                1,
                true,
                false,
                0x825813D36D30F880,
                0xCFEC57ECE3539FDA },
            { "BSScript__Internal__CachedErrorMessageImpl__lambda_a17ca3058d703ad8b712b005778f0f58__",
                &RE::RTTI::BSScript__Internal__CachedErrorMessageImpl__lambda_a17ca3058d703ad8b712b005778f0f58__,
                1,
                true,
                false,
                0xBDDD56F5FD82787C,
                0x502D4543D25D17F4 },
            { "BSScript__Internal__CachedErrorMessageImpl__lambda_a67eb24eeff3dd61491beb7cd5d1210c__",
                &RE::RTTI::BSScript__Internal__CachedErrorMessageImpl__lambda_a67eb24eeff3dd61491beb7cd5d1210c__,
                1,
                true,
                false,
                0x07D80930BC9A1EB6,
                0xAC5736677A2C1BBD },
            { "BSScript__Internal__CachedErrorMessageImpl__lambda_ac9d1c015b1ce4b6e8e396a96b33397c__",
                &RE::RTTI::BSScript__Internal__CachedErrorMessageImpl__lambda_ac9d1c015b1ce4b6e8e396a96b33397c__,
                1,
                true,
                false,
                0x862578825A431646,
                0xFE108AA685E57CF5 },
            { "BSScript__Internal__CachedErrorMessageImpl__lambda_afe24af08c8606322c0e3ea2716e9a6b__",
                &RE::RTTI::BSScript__Internal__CachedErrorMessageImpl__lambda_afe24af08c8606322c0e3ea2716e9a6b__,
                1,
                true,
                false,
                0x7199D0B60717CC09,
                0xD837B73C88CF4D67 },
            { "BSScript__Internal__CachedErrorMessageImpl__lambda_b56ad233994849bac9c0ff30e90c9e36__",
                &RE::RTTI::BSScript__Internal__CachedErrorMessageImpl__lambda_b56ad233994849bac9c0ff30e90c9e36__,
                1,
                true,
                false,
                0x2971769FACD2056E,
                0xB8859F243A673385 },
            { "BSScript__Internal__CachedErrorMessageImpl__lambda_cebff80d595a3bcbb6b5d7e9eeb2691c__",
                &RE::RTTI::BSScript__Internal__CachedErrorMessageImpl__lambda_cebff80d595a3bcbb6b5d7e9eeb2691c__,
                1,
                true,
                false,
                0x4E029CE973FCD50B,
                0x8B36FF9FB65DA1DB },
            { "BSScript__Internal__CachedErrorMessageImpl__lambda_d1243bd1bb263421881e4fa53b47033f__",
                &RE::RTTI::BSScript__Internal__CachedErrorMessageImpl__lambda_d1243bd1bb263421881e4fa53b47033f__,
                1,
                true,
                false,
                0x07E3801CE7C744B3,
                0x2550513F660E6F3C },
            { "BSScript__Internal__CachedErrorMessageImpl__lambda_d54e0c7acc92fa1a6e46f1448fe543ca__",
                &RE::RTTI::BSScript__Internal__CachedErrorMessageImpl__lambda_d54e0c7acc92fa1a6e46f1448fe543ca__,
                1,
                true,
                false,
                0x1880915848D30F16,
                0xB840F937F960E86C },
            { "BSScript__Internal__CachedErrorMessageImpl__lambda_d724855b0a840db5f923f37991684e62__",
                &RE::RTTI::BSScript__Internal__CachedErrorMessageImpl__lambda_d724855b0a840db5f923f37991684e62__,
                1,
                true,
                false,
                0x196CEF35D35E85BF,
                0xACD32A370315AA5D },
            { "BSScript__Internal__CachedErrorMessageImpl__lambda_e3d1bf2621ac5329f03bbb9848b717cc__",
                &RE::RTTI::BSScript__Internal__CachedErrorMessageImpl__lambda_e3d1bf2621ac5329f03bbb9848b717cc__,
                1,
                true,
                false,
                0xAB00E9556C9D2C9E,
                0x452293A205DF219E },
            { "BSScript__Internal__CachedErrorMessageImpl__lambda_e6d1ae7c7baa74ed290d547203b24f00__",
                &RE::RTTI::BSScript__Internal__CachedErrorMessageImpl__lambda_e6d1ae7c7baa74ed290d547203b24f00__,
                1,
                true,
                false,
                0x72B6774A0C8587F7,
                0xF34CE8E95E2017D9 },
            { "BSScript__Internal__CachedErrorMessageImpl__lambda_e98bd5f50e9a61af157ed4150886edae__",
                &RE::RTTI::BSScript__Internal__CachedErrorMessageImpl__lambda_e98bd5f50e9a61af157ed4150886edae__,
                1,
                true,
                false,
                0x747D1B57936B9CE6,
                0x2C077E77A556321B },
            { "BSScript__Internal__CachedErrorMessageImpl__lambda_ebffc878c4deef7195ee3b50a670e44b__",
                &RE::RTTI::BSScript__Internal__CachedErrorMessageImpl__lambda_ebffc878c4deef7195ee3b50a670e44b__,
                1,
                true,
                false,
                0xA216E4EE22812547,
                0x1B1C5645CAA5D423 },
            { "BSScript__Internal__CachedErrorMessageImpl__lambda_f77429c7c2d3e5a37afa2175edab035c__",
                &RE::RTTI::BSScript__Internal__CachedErrorMessageImpl__lambda_f77429c7c2d3e5a37afa2175edab035c__,
                1,
                true,
                false,
                0x32DDF0A344805914,
                0x95114B2F2217D28C },
            { "BSScript__Internal__CachedErrorMessageImpl__lambda_f88c430aaf2fa77b1297bf2532682a21__",
                &RE::RTTI::BSScript__Internal__CachedErrorMessageImpl__lambda_f88c430aaf2fa77b1297bf2532682a21__,
                1,
                true,
                false,
                0x282312946C36EC48,
                0x352823385326D517 },
            { "BSScript__Internal__CachedErrorMessageImpl_std__function_void_BSFixedString___",
                &RE::RTTI::BSScript__Internal__CachedErrorMessageImpl_std__function_void_BSFixedString___,
                1,
                true,
                false,
                0xCBCAE4B5C473C769,
                0xCBCAE4B5C473C769 },
            { "BSTEventSink_BSSysMonFrameCaptured_", &RE::RTTI::BSTEventSink_BSSysMonFrameCaptured_, 1, true, false, 0x0E0785D73A35DA5E, 0x0E0785D73A35DA5E },
            { "BSTEventSink_GameActiveChangeEvent_", &RE::RTTI::BSTEventSink_GameActiveChangeEvent_, 1, true, false, 0x60E10EDAF95A7A63, 0x60E10EDAF95A7A63 },
            { "BSTEventSource_GameActiveChangeEvent_", &RE::RTTI::BSTEventSource_GameActiveChangeEvent_, 1, true, false, 0x1D185576CF83FCB5, 0x1D185576CF83FCB5 },
            { "BSTGlobalEvent__EventSource_GameActiveChangeEvent_",
                &RE::RTTI::BSTGlobalEvent__EventSource_GameActiveChangeEvent_,
                1,
                true,
                false,
                0x406095EAD3C5B6EA,
                0x406095EAD3C5B6EA },
            { "BSTSDMTraits_BSTGlobalEvent__EventSource_GameActiveChangeEvent__BSTSingletonSDMOpStaticBuffer_BSTGlobalEvent__EventSource_GameActiveChangeEvent___",
                &RE::RTTI::BSTSDMTraits_BSTGlobalEvent__EventSource_GameActiveChangeEvent__BSTSingletonSDMOpStaticBuffer_BSTGlobalEvent__EventSource_GameActiveChangeEvent___,
                1,
                true,
                false,
                0x1101E8FB2DC961D4,
                0x1101E8FB2DC961D4 },
            { "BSTSDMTraits_CleanupQueue___BaseObjectQueuePolicy_A0x02971ddc__FormPointerCleanupPolicy_DoNothingProcessPolicy_DoNothingPostCleanupPolicy__"
              "BSTSingletonSDMOpStaticBuffer_CleanupQueue___BaseObjectQueuePolicy_A0x02971ddc__FormPointerCleanupPolicy_DoNothingProcessPolicy_DoNothingPostCleanupPolicy___",
                &RE::RTTI::
                    BSTSDMTraits_CleanupQueue___BaseObjectQueuePolicy_A0x02971ddc__FormPointerCleanupPolicy_DoNothingProcessPolicy_DoNothingPostCleanupPolicy__BSTSingletonSDMOpStaticBuffer_CleanupQueue___BaseObjectQueuePolicy_A0x02971ddc__FormPointerCleanupPolicy_DoNothingProcessPolicy_DoNothingPostCleanupPolicy___,
                1,
                true,
                false,
                0x04A5482CCDF7843C,
                0x04A5482CCDF7843C },
            { "BSTSDMTraits_CleanupQueue___MovieResourceQueuePolicy_A0x02971ddc__MovieResourceCleanupPolicy_DoNothingProcessPolicy_A0x02971ddc__QueuePostCleanupPolicy__"
              "BSTSingletonSDMOpStaticBuffer_CleanupQueue___MovieResourceQueuePolicy_A0x02971ddc__MovieResourceCleanupPolicy_DoNothingProcessPolicy_A0x02971ddc__"
              "QueuePostCleanupPolicy___",
                &RE::RTTI::
                    BSTSDMTraits_CleanupQueue___MovieResourceQueuePolicy_A0x02971ddc__MovieResourceCleanupPolicy_DoNothingProcessPolicy_A0x02971ddc__QueuePostCleanupPolicy__BSTSingletonSDMOpStaticBuffer_CleanupQueue___MovieResourceQueuePolicy_A0x02971ddc__MovieResourceCleanupPolicy_DoNothingProcessPolicy_A0x02971ddc__QueuePostCleanupPolicy___,
                1,
                true,
                false,
                0x73812C038685B754,
                0x73812C038685B754 },
            { "BSTSDMTraits_CleanupQueue___MuzzleFlashQueuePolicy_A0x02971ddc__PointerCleanupPolicy_DoNothingProcessPolicy_DoNothingPostCleanupPolicy__"
              "BSTSingletonSDMOpStaticBuffer_CleanupQueue___MuzzleFlashQueuePolicy_A0x02971ddc__PointerCleanupPolicy_DoNothingProcessPolicy_DoNothingPostCleanupPolicy___",
                &RE::RTTI::
                    BSTSDMTraits_CleanupQueue___MuzzleFlashQueuePolicy_A0x02971ddc__PointerCleanupPolicy_DoNothingProcessPolicy_DoNothingPostCleanupPolicy__BSTSingletonSDMOpStaticBuffer_CleanupQueue___MuzzleFlashQueuePolicy_A0x02971ddc__PointerCleanupPolicy_DoNothingProcessPolicy_DoNothingPostCleanupPolicy___,
                1,
                true,
                false,
                0x7F36057CF3FADF2C,
                0x7F36057CF3FADF2C },
            { "BSTSDMTraits_CleanupQueue___ReferenceQueuePolicy_A0x02971ddc__ReferenceHandleCleanupPolicy_A0x02971ddc__ReferenceHandleProcessPolicy_A0x02971ddc__"
              "QueuePostCleanupPolicy__BSTSingletonSDMOpStaticBuffer_CleanupQueue___ReferenceQueuePolicy_A0x02971ddc__ReferenceHandleCleanupPolicy_A0x02971ddc__"
              "ReferenceHandleProcessPolicy_A0x02971ddc__QueuePostCleanupPolicy___",
                &RE::RTTI::
                    BSTSDMTraits_CleanupQueue___ReferenceQueuePolicy_A0x02971ddc__ReferenceHandleCleanupPolicy_A0x02971ddc__ReferenceHandleProcessPolicy_A0x02971ddc__QueuePostCleanupPolicy__BSTSingletonSDMOpStaticBuffer_CleanupQueue___ReferenceQueuePolicy_A0x02971ddc__ReferenceHandleCleanupPolicy_A0x02971ddc__ReferenceHandleProcessPolicy_A0x02971ddc__QueuePostCleanupPolicy___,
                1,
                true,
                false,
                0x86BF3B91A2862580,
                0x86BF3B91A2862580 },
            { "BSTSDMTraits_CleanupQueue___TempEffectQueuePolicy_DoNothingCleanupPolicy_A0x02971ddc__TempEffectProcessPolicy_DoNothingPostCleanupPolicy__"
              "BSTSingletonSDMOpStaticBuffer_CleanupQueue___TempEffectQueuePolicy_DoNothingCleanupPolicy_A0x02971ddc__TempEffectProcessPolicy_DoNothingPostCleanupPolicy___",
                &RE::RTTI::
                    BSTSDMTraits_CleanupQueue___TempEffectQueuePolicy_DoNothingCleanupPolicy_A0x02971ddc__TempEffectProcessPolicy_DoNothingPostCleanupPolicy__BSTSingletonSDMOpStaticBuffer_CleanupQueue___TempEffectQueuePolicy_DoNothingCleanupPolicy_A0x02971ddc__TempEffectProcessPolicy_DoNothingPostCleanupPolicy___,
                1,
                true,
                false,
                0xD89E67EFA9B2CE60,
                0xD89E67EFA9B2CE60 },
            { "BSTSDMTraits_ClientBIMetrics__HeartBeat__EventSink_BSTSingletonSDMOpStaticBuffer_ClientBIMetrics__HeartBeat__EventSink__",
                &RE::RTTI::BSTSDMTraits_ClientBIMetrics__HeartBeat__EventSink_BSTSingletonSDMOpStaticBuffer_ClientBIMetrics__HeartBeat__EventSink__,
                1,
                true,
                false,
                0x31218D57F0281BAA,
                0x31218D57F0281BAA },
            { "BSTSDMTraits_InstalledContent_BSTSingletonSDMOpStaticBuffer_InstalledContent__",
                &RE::RTTI::BSTSDMTraits_InstalledContent_BSTSingletonSDMOpStaticBuffer_InstalledContent__,
                1,
                true,
                false,
                0xDC9B9C601BFCD008,
                0xDC9B9C601BFCD008 },
            { "BSTSDMTraits_bps__client__Services_BSTSingletonSDMOpStaticBuffer_bps__client__Services__",
                &RE::RTTI::BSTSDMTraits_bps__client__Services_BSTSingletonSDMOpStaticBuffer_bps__client__Services__,
                1,
                true,
                false,
                0xB36CAD288B04A0A6,
                0xB36CAD288B04A0A6 },
            { "BSTSingletonSDMBase_BSTSDMTraits_BSTGlobalEvent__EventSource_GameActiveChangeEvent__BSTSingletonSDMOpStaticBuffer_BSTGlobalEvent__EventSource_GameActiveChangeEvent_"
              "___",
                &RE::RTTI::
                    BSTSingletonSDMBase_BSTSDMTraits_BSTGlobalEvent__EventSource_GameActiveChangeEvent__BSTSingletonSDMOpStaticBuffer_BSTGlobalEvent__EventSource_GameActiveChangeEvent____,
                1,
                true,
                false,
                0xBCF91938225859CF,
                0xBCF91938225859CF },
            { "BSTSingletonSDMBase_BSTSDMTraits_CleanupQueue___BaseObjectQueuePolicy_A0x02971ddc__FormPointerCleanupPolicy_DoNothingProcessPolicy_DoNothingPostCleanupPolicy__"
              "BSTSingletonSDMOpStaticBuffer_CleanupQueue___BaseObjectQueuePolicy_A0x02971ddc__FormPointerCleanupPolicy_DoNothingProcessPolicy_DoNothingPostCleanupPolicy____",
                &RE::RTTI::
                    BSTSingletonSDMBase_BSTSDMTraits_CleanupQueue___BaseObjectQueuePolicy_A0x02971ddc__FormPointerCleanupPolicy_DoNothingProcessPolicy_DoNothingPostCleanupPolicy__BSTSingletonSDMOpStaticBuffer_CleanupQueue___BaseObjectQueuePolicy_A0x02971ddc__FormPointerCleanupPolicy_DoNothingProcessPolicy_DoNothingPostCleanupPolicy____,
                1,
                true,
                false,
                0x2A383BEED2A21EF3,
                0x2A383BEED2A21EF3 },
            { "BSTSingletonSDMBase_BSTSDMTraits_CleanupQueue___MovieResourceQueuePolicy_A0x02971ddc__MovieResourceCleanupPolicy_DoNothingProcessPolicy_A0x02971ddc__"
              "QueuePostCleanupPolicy__BSTSingletonSDMOpStaticBuffer_CleanupQueue___MovieResourceQueuePolicy_A0x02971ddc__MovieResourceCleanupPolicy_DoNothingProcessPolicy_"
              "A0x02971ddc__QueuePostCleanupPolicy____",
                &RE::RTTI::
                    BSTSingletonSDMBase_BSTSDMTraits_CleanupQueue___MovieResourceQueuePolicy_A0x02971ddc__MovieResourceCleanupPolicy_DoNothingProcessPolicy_A0x02971ddc__QueuePostCleanupPolicy__BSTSingletonSDMOpStaticBuffer_CleanupQueue___MovieResourceQueuePolicy_A0x02971ddc__MovieResourceCleanupPolicy_DoNothingProcessPolicy_A0x02971ddc__QueuePostCleanupPolicy____,
                1,
                true,
                false,
                0xFAE4898CA0D9AF1B,
                0xFAE4898CA0D9AF1B },
            { "BSTSingletonSDMBase_BSTSDMTraits_CleanupQueue___MuzzleFlashQueuePolicy_A0x02971ddc__PointerCleanupPolicy_DoNothingProcessPolicy_DoNothingPostCleanupPolicy__"
              "BSTSingletonSDMOpStaticBuffer_CleanupQueue___MuzzleFlashQueuePolicy_A0x02971ddc__PointerCleanupPolicy_DoNothingProcessPolicy_DoNothingPostCleanupPolicy____",
                &RE::RTTI::
                    BSTSingletonSDMBase_BSTSDMTraits_CleanupQueue___MuzzleFlashQueuePolicy_A0x02971ddc__PointerCleanupPolicy_DoNothingProcessPolicy_DoNothingPostCleanupPolicy__BSTSingletonSDMOpStaticBuffer_CleanupQueue___MuzzleFlashQueuePolicy_A0x02971ddc__PointerCleanupPolicy_DoNothingProcessPolicy_DoNothingPostCleanupPolicy____,
                1,
                true,
                false,
                0x587E93AA073B54AF,
                0x587E93AA073B54AF },
            { "BSTSingletonSDMBase_BSTSDMTraits_CleanupQueue___ReferenceQueuePolicy_A0x02971ddc__ReferenceHandleCleanupPolicy_A0x02971ddc__ReferenceHandleProcessPolicy_"
              "A0x02971ddc__QueuePostCleanupPolicy__BSTSingletonSDMOpStaticBuffer_CleanupQueue___ReferenceQueuePolicy_A0x02971ddc__ReferenceHandleCleanupPolicy_A0x02971ddc__"
              "ReferenceHandleProcessPolicy_A0x02971ddc__QueuePostCleanupPolicy____",
                &RE::RTTI::
                    BSTSingletonSDMBase_BSTSDMTraits_CleanupQueue___ReferenceQueuePolicy_A0x02971ddc__ReferenceHandleCleanupPolicy_A0x02971ddc__ReferenceHandleProcessPolicy_A0x02971ddc__QueuePostCleanupPolicy__BSTSingletonSDMOpStaticBuffer_CleanupQueue___ReferenceQueuePolicy_A0x02971ddc__ReferenceHandleCleanupPolicy_A0x02971ddc__ReferenceHandleProcessPolicy_A0x02971ddc__QueuePostCleanupPolicy____,
                1,
                true,
                false,
                0xEE094E1301786AB3,
                0xEE094E1301786AB3 },
            { "BSTSingletonSDMBase_BSTSDMTraits_CleanupQueue___TempEffectQueuePolicy_DoNothingCleanupPolicy_A0x02971ddc__TempEffectProcessPolicy_DoNothingPostCleanupPolicy__"
              "BSTSingletonSDMOpStaticBuffer_CleanupQueue___TempEffectQueuePolicy_DoNothingCleanupPolicy_A0x02971ddc__TempEffectProcessPolicy_DoNothingPostCleanupPolicy____",
                &RE::RTTI::
                    BSTSingletonSDMBase_BSTSDMTraits_CleanupQueue___TempEffectQueuePolicy_DoNothingCleanupPolicy_A0x02971ddc__TempEffectProcessPolicy_DoNothingPostCleanupPolicy__BSTSingletonSDMOpStaticBuffer_CleanupQueue___TempEffectQueuePolicy_DoNothingCleanupPolicy_A0x02971ddc__TempEffectProcessPolicy_DoNothingPostCleanupPolicy____,
                1,
                true,
                false,
                0x9999C0E8EB47F84F,
                0x9999C0E8EB47F84F },
            { "BSTSingletonSDMBase_BSTSDMTraits_ClientBIMetrics__HeartBeat__EventSink_BSTSingletonSDMOpStaticBuffer_ClientBIMetrics__HeartBeat__EventSink___",
                &RE::RTTI::BSTSingletonSDMBase_BSTSDMTraits_ClientBIMetrics__HeartBeat__EventSink_BSTSingletonSDMOpStaticBuffer_ClientBIMetrics__HeartBeat__EventSink___,
                1,
                true,
                false,
                0xB307E483E5899195,
                0xB307E483E5899195 },
            { "BSTSingletonSDMBase_BSTSDMTraits_InstalledContent_BSTSingletonSDMOpStaticBuffer_InstalledContent___",
                &RE::RTTI::BSTSingletonSDMBase_BSTSDMTraits_InstalledContent_BSTSingletonSDMOpStaticBuffer_InstalledContent___,
                1,
                true,
                false,
                0x3596F16760C7D6A7,
                0x3596F16760C7D6A7 },
            { "BSTSingletonSDMBase_BSTSDMTraits_bps__client__Services_BSTSingletonSDMOpStaticBuffer_bps__client__Services___",
                &RE::RTTI::BSTSingletonSDMBase_BSTSDMTraits_bps__client__Services_BSTSingletonSDMOpStaticBuffer_bps__client__Services___,
                1,
                true,
                false,
                0xB5AFCA5FCE0CFC09,
                0xB5AFCA5FCE0CFC09 },
            { "BSTSingletonSDMOpStaticBuffer_BSTGlobalEvent__EventSource_GameActiveChangeEvent__",
                &RE::RTTI::BSTSingletonSDMOpStaticBuffer_BSTGlobalEvent__EventSource_GameActiveChangeEvent__,
                1,
                true,
                false,
                0xD6C95DBC5CAF60D9,
                0xD6C95DBC5CAF60D9 },
            { "BSTSingletonSDMOpStaticBuffer_CleanupQueue___BaseObjectQueuePolicy_A0x02971ddc__FormPointerCleanupPolicy_DoNothingProcessPolicy_DoNothingPostCleanupPolicy__",
                &RE::RTTI::
                    BSTSingletonSDMOpStaticBuffer_CleanupQueue___BaseObjectQueuePolicy_A0x02971ddc__FormPointerCleanupPolicy_DoNothingProcessPolicy_DoNothingPostCleanupPolicy__,
                1,
                true,
                false,
                0xA93B3B20EDBB5012,
                0xA93B3B20EDBB5012 },
            { "BSTSingletonSDMOpStaticBuffer_CleanupQueue___MovieResourceQueuePolicy_A0x02971ddc__MovieResourceCleanupPolicy_DoNothingProcessPolicy_A0x02971ddc__"
              "QueuePostCleanupPolicy__",
                &RE::RTTI::
                    BSTSingletonSDMOpStaticBuffer_CleanupQueue___MovieResourceQueuePolicy_A0x02971ddc__MovieResourceCleanupPolicy_DoNothingProcessPolicy_A0x02971ddc__QueuePostCleanupPolicy__,
                1,
                true,
                false,
                0x825FEC1EF2AA31D0,
                0x825FEC1EF2AA31D0 },
            { "BSTSingletonSDMOpStaticBuffer_CleanupQueue___MuzzleFlashQueuePolicy_A0x02971ddc__PointerCleanupPolicy_DoNothingProcessPolicy_DoNothingPostCleanupPolicy__",
                &RE::RTTI::
                    BSTSingletonSDMOpStaticBuffer_CleanupQueue___MuzzleFlashQueuePolicy_A0x02971ddc__PointerCleanupPolicy_DoNothingProcessPolicy_DoNothingPostCleanupPolicy__,
                1,
                true,
                false,
                0x365425C2BDBC3019,
                0x365425C2BDBC3019 },
            { "BSTSingletonSDMOpStaticBuffer_CleanupQueue___ReferenceQueuePolicy_A0x02971ddc__ReferenceHandleCleanupPolicy_A0x02971ddc__ReferenceHandleProcessPolicy_A0x02971ddc__"
              "QueuePostCleanupPolicy__",
                &RE::RTTI::
                    BSTSingletonSDMOpStaticBuffer_CleanupQueue___ReferenceQueuePolicy_A0x02971ddc__ReferenceHandleCleanupPolicy_A0x02971ddc__ReferenceHandleProcessPolicy_A0x02971ddc__QueuePostCleanupPolicy__,
                1,
                true,
                false,
                0x65FD311104E91A23,
                0x65FD311104E91A23 },
            { "BSTSingletonSDMOpStaticBuffer_CleanupQueue___TempEffectQueuePolicy_DoNothingCleanupPolicy_A0x02971ddc__TempEffectProcessPolicy_DoNothingPostCleanupPolicy__",
                &RE::RTTI::
                    BSTSingletonSDMOpStaticBuffer_CleanupQueue___TempEffectQueuePolicy_DoNothingCleanupPolicy_A0x02971ddc__TempEffectProcessPolicy_DoNothingPostCleanupPolicy__,
                1,
                true,
                false,
                0x7FCD86AF5655BAED,
                0x7FCD86AF5655BAED },
            { "BSTSingletonSDMOpStaticBuffer_ClientBIMetrics__HeartBeat__EventSink_",
                &RE::RTTI::BSTSingletonSDMOpStaticBuffer_ClientBIMetrics__HeartBeat__EventSink_,
                1,
                true,
                false,
                0xA4E3AD115C55B940,
                0xA4E3AD115C55B940 },
            { "BSTSingletonSDMOpStaticBuffer_InstalledContent_",
                &RE::RTTI::BSTSingletonSDMOpStaticBuffer_InstalledContent_,
                1,
                true,
                false,
                0xF67D5B88E1260C67,
                0xF67D5B88E1260C67 },
            { "BSTSingletonSDMOpStaticBuffer_bps__client__Services_",
                &RE::RTTI::BSTSingletonSDMOpStaticBuffer_bps__client__Services_,
                1,
                true,
                false,
                0x008A3AA1C28CD718,
                0x008A3AA1C28CD718 },
            { "BSTSingletonSDM_BSTGlobalEvent__EventSource_GameActiveChangeEvent__BSTSingletonSDMOpStaticBuffer_",
                &RE::RTTI::BSTSingletonSDM_BSTGlobalEvent__EventSource_GameActiveChangeEvent__BSTSingletonSDMOpStaticBuffer_,
                1,
                true,
                false,
                0xCBEA75B9B7D74F0E,
                0xCBEA75B9B7D74F0E },
            { "BSTSingletonSDM_CleanupQueue___BaseObjectQueuePolicy_A0x02971ddc__FormPointerCleanupPolicy_DoNothingProcessPolicy_DoNothingPostCleanupPolicy__"
              "BSTSingletonSDMOpStaticBuffer_",
                &RE::RTTI::
                    BSTSingletonSDM_CleanupQueue___BaseObjectQueuePolicy_A0x02971ddc__FormPointerCleanupPolicy_DoNothingProcessPolicy_DoNothingPostCleanupPolicy__BSTSingletonSDMOpStaticBuffer_,
                1,
                true,
                false,
                0x599D0299137B6663,
                0x599D0299137B6663 },
            { "BSTSingletonSDM_CleanupQueue___MovieResourceQueuePolicy_A0x02971ddc__MovieResourceCleanupPolicy_DoNothingProcessPolicy_A0x02971ddc__QueuePostCleanupPolicy__"
              "BSTSingletonSDMOpStaticBuffer_",
                &RE::RTTI::
                    BSTSingletonSDM_CleanupQueue___MovieResourceQueuePolicy_A0x02971ddc__MovieResourceCleanupPolicy_DoNothingProcessPolicy_A0x02971ddc__QueuePostCleanupPolicy__BSTSingletonSDMOpStaticBuffer_,
                1,
                true,
                false,
                0x0092C3DC74D3ACD9,
                0x0092C3DC74D3ACD9 },
            { "BSTSingletonSDM_CleanupQueue___MuzzleFlashQueuePolicy_A0x02971ddc__PointerCleanupPolicy_DoNothingProcessPolicy_DoNothingPostCleanupPolicy__"
              "BSTSingletonSDMOpStaticBuffer_",
                &RE::RTTI::
                    BSTSingletonSDM_CleanupQueue___MuzzleFlashQueuePolicy_A0x02971ddc__PointerCleanupPolicy_DoNothingProcessPolicy_DoNothingPostCleanupPolicy__BSTSingletonSDMOpStaticBuffer_,
                1,
                true,
                false,
                0x5A992F27DA940666,
                0x5A992F27DA940666 },
            { "BSTSingletonSDM_CleanupQueue___ReferenceQueuePolicy_A0x02971ddc__ReferenceHandleCleanupPolicy_A0x02971ddc__ReferenceHandleProcessPolicy_A0x02971ddc__"
              "QueuePostCleanupPolicy__BSTSingletonSDMOpStaticBuffer_",
                &RE::RTTI::
                    BSTSingletonSDM_CleanupQueue___ReferenceQueuePolicy_A0x02971ddc__ReferenceHandleCleanupPolicy_A0x02971ddc__ReferenceHandleProcessPolicy_A0x02971ddc__QueuePostCleanupPolicy__BSTSingletonSDMOpStaticBuffer_,
                1,
                true,
                false,
                0xF841A8DFA5EDD014,
                0xF841A8DFA5EDD014 },
            { "BSTSingletonSDM_CleanupQueue___TempEffectQueuePolicy_DoNothingCleanupPolicy_A0x02971ddc__TempEffectProcessPolicy_DoNothingPostCleanupPolicy__"
              "BSTSingletonSDMOpStaticBuffer_",
                &RE::RTTI::
                    BSTSingletonSDM_CleanupQueue___TempEffectQueuePolicy_DoNothingCleanupPolicy_A0x02971ddc__TempEffectProcessPolicy_DoNothingPostCleanupPolicy__BSTSingletonSDMOpStaticBuffer_,
                1,
                true,
                false,
                0xF6062D9CFA9E10B6,
                0xF6062D9CFA9E10B6 },
            { "BSTSingletonSDM_ClientBIMetrics__HeartBeat__EventSink_BSTSingletonSDMOpStaticBuffer_",
                &RE::RTTI::BSTSingletonSDM_ClientBIMetrics__HeartBeat__EventSink_BSTSingletonSDMOpStaticBuffer_,
                1,
                true,
                false,
                0x52B0CA1195247413,
                0x52B0CA1195247413 },
            { "BSTSingletonSDM_InstalledContent_BSTSingletonSDMOpStaticBuffer_",
                &RE::RTTI::BSTSingletonSDM_InstalledContent_BSTSingletonSDMOpStaticBuffer_,
                1,
                true,
                false,
                0xCA5D2470FA88B24E,
                0xCA5D2470FA88B24E },
            { "BSTSingletonSDM_bps__client__Services_BSTSingletonSDMOpStaticBuffer_",
                &RE::RTTI::BSTSingletonSDM_bps__client__Services_BSTSingletonSDMOpStaticBuffer_,
                1,
                true,
                false,
                0x9346155D434816FF,
                0x9346155D434816FF },
            { "CleanupQueue___BaseObjectQueuePolicy_A0x02971ddc__FormPointerCleanupPolicy_DoNothingProcessPolicy_DoNothingPostCleanupPolicy_",
                &RE::RTTI::CleanupQueue___BaseObjectQueuePolicy_A0x02971ddc__FormPointerCleanupPolicy_DoNothingProcessPolicy_DoNothingPostCleanupPolicy_,
                1,
                true,
                false,
                0xA6D088935B0DB01B,
                0xA6D088935B0DB01B },
            { "CleanupQueue___MovieResourceQueuePolicy_A0x02971ddc__MovieResourceCleanupPolicy_DoNothingProcessPolicy_A0x02971ddc__QueuePostCleanupPolicy_",
                &RE::RTTI::CleanupQueue___MovieResourceQueuePolicy_A0x02971ddc__MovieResourceCleanupPolicy_DoNothingProcessPolicy_A0x02971ddc__QueuePostCleanupPolicy_,
                1,
                true,
                false,
                0x8840BA91522EAF45,
                0x8840BA91522EAF45 },
            { "CleanupQueue___MuzzleFlashQueuePolicy_A0x02971ddc__PointerCleanupPolicy_DoNothingProcessPolicy_DoNothingPostCleanupPolicy_",
                &RE::RTTI::CleanupQueue___MuzzleFlashQueuePolicy_A0x02971ddc__PointerCleanupPolicy_DoNothingProcessPolicy_DoNothingPostCleanupPolicy_,
                1,
                true,
                false,
                0xAC0BA2018ED2717A,
                0xAC0BA2018ED2717A },
            { "CleanupQueue___ReferenceQueuePolicy_A0x02971ddc__ReferenceHandleCleanupPolicy_A0x02971ddc__ReferenceHandleProcessPolicy_A0x02971ddc__QueuePostCleanupPolicy_",
                &RE::RTTI::
                    CleanupQueue___ReferenceQueuePolicy_A0x02971ddc__ReferenceHandleCleanupPolicy_A0x02971ddc__ReferenceHandleProcessPolicy_A0x02971ddc__QueuePostCleanupPolicy_,
                1,
                true,
                false,
                0xB17D2BCD12E8BCAC,
                0xB17D2BCD12E8BCAC },
            { "CleanupQueue___TempEffectQueuePolicy_DoNothingCleanupPolicy_A0x02971ddc__TempEffectProcessPolicy_DoNothingPostCleanupPolicy_",
                &RE::RTTI::CleanupQueue___TempEffectQueuePolicy_DoNothingCleanupPolicy_A0x02971ddc__TempEffectProcessPolicy_DoNothingPostCleanupPolicy_,
                1,
                true,
                false,
                0xB36BD44529784506,
                0xB36BD44529784506 },
            { "ClientBIMetrics__HeartBeat__EventSink", &RE::RTTI::ClientBIMetrics__HeartBeat__EventSink, 1, true, false, 0x184061F096C1BEEF, 0x184061F096C1BEEF },
            { "ClientBIMetrics__PrebuiltHTTPSPost__Implementation",
                &RE::RTTI::ClientBIMetrics__PrebuiltHTTPSPost__Implementation,
                1,
                true,
                false,
                0x99F4F39FC81E5C62,
                0x99F4F39FC81E5C62 },
            { "ClientBIPrebuiltHTTPSPostPrivate__CurlHTTPSPost",
                &RE::RTTI::ClientBIPrebuiltHTTPSPostPrivate__CurlHTTPSPost,
                1,
                true,
                false,
                0xF2A240006C375CB9,
                0xF2A240006C375CB9 },
            { "ConfirmResetCallback", &RE::RTTI::ConfirmResetCallback, 1, true, false, 0xE0928691B0FADECC, 0xE0928691B0FADECC },
            { "DLCPurchased__OpenVisitCreationClubCallback", &RE::RTTI::DLCPurchased__OpenVisitCreationClubCallback, 1, true, false, 0xFC61B95509F6ED79, 0xFC61B95509F6ED79 },
            { "DLCPurchased__PurchasedDLCDialogCallback", &RE::RTTI::DLCPurchased__PurchasedDLCDialogCallback, 1, true, false, 0xD0D707974D8AAE65, 0xD0D707974D8AAE65 },
            { "DescriptionBox", &RE::RTTI::DescriptionBox, 1, true, false, 0x76EAAE6773F8FE36, 0x76EAAE6773F8FE36 },
            { "DownloadDataPrompt_Callback", &RE::RTTI::DownloadDataPrompt_Callback, 1, true, false, 0xD61F43D10B947B58, 0xD61F43D10B947B58 },
            { "DownloadProgressBar", &RE::RTTI::DownloadProgressBar, 1, true, false, 0xC355C28AD1F91B5B, 0xC355C28AD1F91B5B },
            { "DownloadingPopUp", &RE::RTTI::DownloadingPopUp, 1, true, false, 0x393D526091E9854F, 0x393D526091E9854F },
            { "FilterSideBar", &RE::RTTI::FilterSideBar, 1, true, false, 0x6E4EFB8CF75CEA61, 0x6E4EFB8CF75CEA61 },
            { "Gallery_Entry", &RE::RTTI::Gallery_Entry, 1, true, false, 0x92EFCDFE6D7C5ACE, 0x92EFCDFE6D7C5ACE },
            { "GameScript____LinkParentFunctor__lambda_279b752f9d28d4e31e0eea6cf2fb3408__",
                &RE::RTTI::GameScript____LinkParentFunctor__lambda_279b752f9d28d4e31e0eea6cf2fb3408__,
                1,
                true,
                false,
                0xF346DE7E4253154E,
                0x78A7EFD30390A338 },
            { "GameScript____LinkParentFunctor__lambda_5cef17808974adc31a1f0250e5fe8bb9__",
                &RE::RTTI::GameScript____LinkParentFunctor__lambda_5cef17808974adc31a1f0250e5fe8bb9__,
                1,
                true,
                false,
                0x9DDEF51C57D21224,
                0xAC0C9ED1FCA67CA7 },
            { "GameScript____LinkParentFunctor__lambda_5f8657270c87ce67137a040a465f40f9__",
                &RE::RTTI::GameScript____LinkParentFunctor__lambda_5f8657270c87ce67137a040a465f40f9__,
                1,
                true,
                false,
                0xA7F1FFD1F727ACCC,
                0xE77421C406B77A8E },
            { "GameScript____LinkParentFunctor__lambda_76eb11d40504f7df6a348f2fd406ace1__",
                &RE::RTTI::GameScript____LinkParentFunctor__lambda_76eb11d40504f7df6a348f2fd406ace1__,
                1,
                true,
                false,
                0x8967CE48E29BEAE8,
                0x839F2CEC31EF6844 },
            { "GameScript____StoryEventArguments_GameScript____FormStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__"
              "EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__"
              "EmptyStoryEventArgConverter_",
                &RE::RTTI::
                    GameScript____StoryEventArguments_GameScript____FormStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_,
                1,
                true,
                false,
                0x046E15BD62ADCBB1,
                0x046E15BD62ADCBB1 },
            { "GameScript____StoryEventArguments_GameScript____KeywordStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__"
              "RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__"
              "UIntStoryEventArgConverter_",
                &RE::
                    RTTI::
                        GameScript____StoryEventArguments_GameScript____KeywordStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_,
                1,
                true,
                true,
                0xFBD7EC8002CB5992,
                0xFBD7EC8002CB5992 },
            { "GameScript____StoryEventArguments_GameScript____LocationStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__"
              "EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__"
              "EmptyStoryEventArgConverter_",
                &RE::RTTI::
                    GameScript____StoryEventArguments_GameScript____LocationStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_,
                1,
                true,
                false,
                0x71A9AB6EB841D1DC,
                0x71A9AB6EB841D1DC },
            { "GameScript____StoryEventArguments_GameScript____LocationStoryEventArgConverter_GameScript__A0x3f7f3736__FormStoryEventArgConverter_GameScript__A0x3f7f3736__"
              "EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__"
              "EmptyStoryEventArgConverter_",
                &RE::RTTI::
                    GameScript____StoryEventArguments_GameScript____LocationStoryEventArgConverter_GameScript__A0x3f7f3736__FormStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_,
                1,
                true,
                false,
                0x469283AEF03EF47A,
                0x469283AEF03EF47A },
            { "GameScript____StoryEventArguments_GameScript____LocationStoryEventArgConverter_GameScript__A0x3f7f3736__FormStoryEventArgConverter_GameScript__A0x3f7f3736__"
              "UIntStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__"
              "EmptyStoryEventArgConverter_",
                &RE::RTTI::
                    GameScript____StoryEventArguments_GameScript____LocationStoryEventArgConverter_GameScript__A0x3f7f3736__FormStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_,
                1,
                true,
                false,
                0xCAFCF7AF4A07997B,
                0xCAFCF7AF4A07997B },
            { "GameScript____StoryEventArguments_GameScript____LocationStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__"
              "EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__"
              "EmptyStoryEventArgConverter_",
                &RE::RTTI::
                    GameScript____StoryEventArguments_GameScript____LocationStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_,
                1,
                true,
                false,
                0xD1F1A70689CEAA37,
                0xD1F1A70689CEAA37 },
            { "GameScript____StoryEventArguments_GameScript____LocationStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__"
              "RefStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__"
              "EmptyStoryEventArgConverter_",
                &RE::RTTI::
                    GameScript____StoryEventArguments_GameScript____LocationStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_,
                1,
                true,
                false,
                0x945783BD3D05D15C,
                0x945783BD3D05D15C },
            { "GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__BoolStoryEventArgConverter_GameScript__A0x3f7f3736__"
              "EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__"
              "EmptyStoryEventArgConverter_",
                &RE::RTTI::
                    GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__BoolStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_,
                1,
                true,
                false,
                0x7E10E9BC8D08D290,
                0x7E10E9BC8D08D290 },
            { "GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__"
              "EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__"
              "EmptyStoryEventArgConverter_",
                &RE::RTTI::
                    GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_,
                1,
                true,
                false,
                0x5D55A277072E3D38,
                0x5D55A277072E3D38 },
            { "GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__FormStoryEventArgConverter_GameScript__A0x3f7f3736__"
              "EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__"
              "EmptyStoryEventArgConverter_",
                &RE::RTTI::
                    GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__FormStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_,
                1,
                true,
                false,
                0xBF5AA3B93B22F756,
                0xBF5AA3B93B22F756 },
            { "GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__FormStoryEventArgConverter_GameScript__A0x3f7f3736__"
              "LocationStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__"
              "EmptyStoryEventArgConverter_",
                &RE::RTTI::
                    GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__FormStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_,
                1,
                true,
                false,
                0x74492F797EF6CEE7,
                0x74492F797EF6CEE7 },
            { "GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__"
              "EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__"
              "EmptyStoryEventArgConverter_",
                &RE::RTTI::
                    GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_,
                1,
                true,
                false,
                0x48034A1C8469A2C1,
                0x48034A1C8469A2C1 },
            { "GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__"
              "FormStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__"
              "EmptyStoryEventArgConverter_",
                &RE::RTTI::
                    GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__FormStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_,
                1,
                true,
                false,
                0x6137F78EE8463171,
                0x6137F78EE8463171 },
            { "GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__"
              "LocationStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__"
              "EmptyStoryEventArgConverter_",
                &RE::RTTI::
                    GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_,
                1,
                true,
                false,
                0x57E5C8A0E279BFFE,
                0x57E5C8A0E279BFFE },
            { "GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__"
              "EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__"
              "EmptyStoryEventArgConverter_",
                &RE::RTTI::
                    GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_,
                1,
                true,
                false,
                0x67C2ABCE89E0038D,
                0x67C2ABCE89E0038D },
            { "GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__"
              "FormStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__"
              "EmptyStoryEventArgConverter_",
                &RE::RTTI::
                    GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__FormStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_,
                1,
                true,
                false,
                0x89926C79884E226B,
                0x89926C79884E226B },
            { "GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__"
              "FormStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__"
              "EmptyStoryEventArgConverter_",
                &RE::RTTI::
                    GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__FormStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_,
                1,
                true,
                false,
                0xFFA40BAF5CE48092,
                0xFFA40BAF5CE48092 },
            { "GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__"
              "LocationStoryEventArgConverter_GameScript__A0x3f7f3736__BoolStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__"
              "EmptyStoryEventArgConverter_",
                &RE::RTTI::
                    GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__BoolStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_,
                1,
                true,
                false,
                0x2B01C7254D1E7A0A,
                0x2B01C7254D1E7A0A },
            { "GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__"
              "LocationStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__"
              "EmptyStoryEventArgConverter_",
                &RE::RTTI::
                    GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_,
                1,
                true,
                false,
                0xE9B4DCA8D67F8369,
                0xE9B4DCA8D67F8369 },
            { "GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__"
              "LocationStoryEventArgConverter_GameScript__A0x3f7f3736__FormStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__"
              "EmptyStoryEventArgConverter_",
                &RE::RTTI::
                    GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__FormStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_,
                1,
                true,
                false,
                0x1E307E5744116C08,
                0x1E307E5744116C08 },
            { "GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__"
              "LocationStoryEventArgConverter_GameScript__A0x3f7f3736__FormStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__"
              "EmptyStoryEventArgConverter_",
                &RE::RTTI::
                    GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__FormStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_,
                1,
                true,
                false,
                0x3BFA8B59CE9E1CBF,
                0x3BFA8B59CE9E1CBF },
            { "GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__"
              "LocationStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__"
              "EmptyStoryEventArgConverter_",
                &RE::RTTI::
                    GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_,
                1,
                true,
                false,
                0x1663E70F01ADB25E,
                0x1663E70F01ADB25E },
            { "GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__"
              "LocationStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__"
              "EmptyStoryEventArgConverter_",
                &RE::RTTI::
                    GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_,
                1,
                true,
                false,
                0x5529F1D5EB426B43,
                0x5529F1D5EB426B43 },
            { "GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__"
              "UIntStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__"
              "EmptyStoryEventArgConverter_",
                &RE::RTTI::
                    GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_,
                1,
                true,
                false,
                0xC91B8AE663CE68E7,
                0xC91B8AE663CE68E7 },
            { "GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__"
              "EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__"
              "EmptyStoryEventArgConverter_",
                &RE::RTTI::
                    GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_,
                1,
                true,
                false,
                0x7A8D4F0F51DFDE40,
                0x7A8D4F0F51DFDE40 },
            { "GameScript____StoryEventArguments_GameScript____UIntStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__"
              "EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__"
              "EmptyStoryEventArgConverter_",
                &RE::RTTI::
                    GameScript____StoryEventArguments_GameScript____UIntStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_,
                1,
                true,
                false,
                0x4C9E1F2D86A152FF,
                0x4C9E1F2D86A152FF },
            { "ImageCreationThread", &RE::RTTI::ImageCreationThread, 1, true, false, 0x50AF1F5D65194CCB, 0x50AF1F5D65194CCB },
            { "InfiniteList", &RE::RTTI::InfiniteList, 1, true, false, 0x457E3C5D1F90B411, 0x457E3C5D1F90B411 },
            { "InstalledContent", &RE::RTTI::InstalledContent, 1, true, false, 0x87C46164BD075296, 0x87C46164BD075296 },
            { "InterfacedClass", &RE::RTTI::InterfacedClass, 1, true, false, 0xEB868032F35D7664, 0xEB868032F35D7664 },
            { "LoadGameDifferentLoadOrderCallBack", &RE::RTTI::LoadGameDifferentLoadOrderCallBack, 1, true, false, 0xB279D891A4B293EA, 0xB279D891A4B293EA },
            { "LoadOrder", &RE::RTTI::LoadOrder, 1, true, false, 0x7BCE6E9556A82BB3, 0x7BCE6E9556A82BB3 },
            { "LoadOrderArchive", &RE::RTTI::LoadOrderArchive, 1, true, false, 0xD755A4DF829C211B, 0xD755A4DF829C211B },
            { "LoadOrderBox", &RE::RTTI::LoadOrderBox, 1, true, false, 0x82C5BBA456CFE18C, 0x82C5BBA456CFE18C },
            { "LoadOrderEntry", &RE::RTTI::LoadOrderEntry, 1, true, false, 0x3264FBCE609E63AD, 0x3264FBCE609E63AD },
            { "LoadOrderEntry_CC", &RE::RTTI::LoadOrderEntry_CC, 1, true, false, 0xBD9EC7D01888A2DC, 0xBD9EC7D01888A2DC },
            { "LoadOrder_SSB", &RE::RTTI::LoadOrder_SSB, 1, true, false, 0x32A1449A40546C68, 0x32A1449A40546C68 },
            { "LockFreeQueue_TextureCreator__createTask_", &RE::RTTI::LockFreeQueue_TextureCreator__createTask_, 1, true, false, 0x28B0D7379EAA653F, 0x28B0D7379EAA653F },
            { "LoginMenu", &RE::RTTI::LoginMenu, 1, true, false, 0x73A60BAEA92FD13D, 0x73A60BAEA92FD13D },
            { "LoginPortal__AsyncModRequest", &RE::RTTI::LoginPortal__AsyncModRequest, 1, true, false, 0x82AB14E472D5947A, 0x82AB14E472D5947A },
            { "LoginPortal__ErrorMessageCallback", &RE::RTTI::LoginPortal__ErrorMessageCallback, 1, true, false, 0x5C0CD53E2489E5F9, 0x5C0CD53E2489E5F9 },
            { "LoginPortal__GetIntRequest", &RE::RTTI::LoginPortal__GetIntRequest, 1, true, false, 0x8652A4F3DDC6BFFD, 0x8652A4F3DDC6BFFD },
            { "LoginPortal__SavedGFxValueRequest", &RE::RTTI::LoginPortal__SavedGFxValueRequest, 1, true, false, 0x03B62A30C3F90DBB, 0x03B62A30C3F90DBB },
            { "LoginPortal__StringStringRequest", &RE::RTTI::LoginPortal__StringStringRequest, 1, true, false, 0x6569046652985836, 0x6569046652985836 },
            { "LoginPortal__serverStatus__ServerStatusDialogCallback",
                &RE::RTTI::LoginPortal__serverStatus__ServerStatusDialogCallback,
                1,
                true,
                false,
                0x5FF8DC596BD8D798,
                0x5FF8DC596BD8D798 },
            { "MarketplaceBundleContent", &RE::RTTI::MarketplaceBundleContent, 1, true, false, 0xCD55BDDAF5D4B405, 0xCD55BDDAF5D4B405 },
            { "MarketplaceContent", &RE::RTTI::MarketplaceContent, 1, true, false, 0x784A186F8749C62D, 0x784A186F8749C62D },
            { "MarketplaceContentCollection", &RE::RTTI::MarketplaceContentCollection, 1, true, false, 0x04E1317B03324619, 0x04E1317B03324619 },
            { "MarketplaceDataProducer", &RE::RTTI::MarketplaceDataProducer, 1, true, false, 0x9E1B76B18505A5A2, 0x9E1B76B18505A5A2 },
            { "MarketplaceGameState__gameActiveListener", &RE::RTTI::MarketplaceGameState__gameActiveListener, 1, true, false, 0x8A8D2E1D0F885182, 0x8A8D2E1D0F885182 },
            { "MarketplaceMenu", &RE::RTTI::MarketplaceMenu, 1, true, false, 0x27C1245CA8ECC09F, 0x27C1245CA8ECC09F },
            { "MarketplaceMenu__errorCallback", &RE::RTTI::MarketplaceMenu__errorCallback, 1, true, false, 0x25EC2C4D89EFA0F5, 0x25EC2C4D89EFA0F5 },
            { "MarketplaceMessages__OkMessageCallback", &RE::RTTI::MarketplaceMessages__OkMessageCallback, 1, true, false, 0xF3F49BF687AA258D, 0xF3F49BF687AA258D },
            { "MarketplaceMessages__yesNoMessageCallback", &RE::RTTI::MarketplaceMessages__yesNoMessageCallback, 1, true, false, 0x4BE79188E3894877, 0x4BE79188E3894877 },
            { "MissingContent", &RE::RTTI::MissingContent, 1, true, false, 0xB089ADB2EA381290, 0xB089ADB2EA381290 },
            { "ModManager__ErrorMessageCallback", &RE::RTTI::ModManager__ErrorMessageCallback, 1, true, false, 0xFD522EFEFC13A289, 0xFD522EFEFC13A289 },
            { "OfflineLoadOrder", &RE::RTTI::OfflineLoadOrder, 1, true, false, 0x3788543AD993F2DC, 0x3788543AD993F2DC },
            { "Options", &RE::RTTI::Options, 1, true, false, 0x20E6070F1AB9C28D, 0x20E6070F1AB9C28D },
            { "ReloadProgressBar", &RE::RTTI::ReloadProgressBar, 1, true, false, 0x41E2485F1080BA18, 0x41E2485F1080BA18 },
            { "Scaleform__DefaultAcquireInterface", &RE::RTTI::Scaleform__DefaultAcquireInterface, 1, true, false, 0x19C99A1F3CA8C765, 0x19C99A1F3CA8C765 },
            { "ScrollBar", &RE::RTTI::ScrollBar, 1, true, false, 0x7164CBE0C74B5BE1, 0x7164CBE0C74B5BE1 },
            { "ScrollBar_Horizontal", &RE::RTTI::ScrollBar_Horizontal, 1, true, false, 0xE1ACEAD5282345CE, 0xE1ACEAD5282345CE },
            { "SearchPage", &RE::RTTI::SearchPage, 1, true, false, 0x34D2236797B7A35A, 0x34D2236797B7A35A },
            { "SearchResultsPage", &RE::RTTI::SearchResultsPage, 1, true, false, 0x434F898DF21EC332, 0x434F898DF21EC332 },
            { "SideBar", &RE::RTTI::SideBar, 1, true, false, 0x6A9CDD091838AD5F, 0x6A9CDD091838AD5F },
            { "Sizing__mpBoxSizer", &RE::RTTI::Sizing__mpBoxSizer, 1, true, false, 0xD66DA9C6E60CAB6C, 0xD66DA9C6E60CAB6C },
            { "Sizing__mpButtonSizer", &RE::RTTI::Sizing__mpButtonSizer, 1, true, false, 0xC861925F3830D499, 0xC861925F3830D499 },
            { "Sizing__mpSizer", &RE::RTTI::Sizing__mpSizer, 1, true, false, 0xA7B1F2AB84D07BFD, 0xA7B1F2AB84D07BFD },
            { "StartMenuBase__BNetParentalControlCallback", &RE::RTTI::StartMenuBase__BNetParentalControlCallback, 1, true, false, 0x647DE730CAE424D0, 0x647DE730CAE424D0 },
            { "StartMenuBase__noConnectionLoadOrder", &RE::RTTI::StartMenuBase__noConnectionLoadOrder, 1, true, false, 0x9F5C4C893822DF77, 0x9F5C4C893822DF77 },
            { "StorageSpaceBar", &RE::RTTI::StorageSpaceBar, 1, true, false, 0x48BF7F1E4FD68A7D, 0x48BF7F1E4FD68A7D },
            { "TagField", &RE::RTTI::TagField, 1, true, false, 0x51CF2B88643FACB5, 0x51CF2B88643FACB5 },
            { "UI_BarButton", &RE::RTTI::UI_BarButton, 1, true, false, 0x8FCC896CFD6D96B5, 0x8FCC896CFD6D96B5 },
            { "UI_Button3", &RE::RTTI::UI_Button3, 1, true, false, 0xAAAEEF94BB7FBC69, 0xAAAEEF94BB7FBC69 },
            { "UI_Gallery", &RE::RTTI::UI_Gallery, 1, true, false, 0x453532A255F26D22, 0x453532A255F26D22 },
            { "UI_MarkdownText", &RE::RTTI::UI_MarkdownText, 1, true, false, 0x5E4ED2098108C3DE, 0x5E4ED2098108C3DE },
            { "UI_ScrollingBannerList", &RE::RTTI::UI_ScrollingBannerList, 1, true, false, 0x40FA390FE9C98841, 0x40FA390FE9C98841 },
            { "UI_ScrollingList", &RE::RTTI::UI_ScrollingList, 1, true, false, 0x5697BF48C5331C1B, 0x5697BF48C5331C1B },
            { "UI_Text", &RE::RTTI::UI_Text, 1, true, false, 0xF3D2D73354353003, 0xF3D2D73354353003 },
            { "UI_Text2", &RE::RTTI::UI_Text2, 1, true, false, 0x3D46C93A32106F53, 0x3D46C93A32106F53 },
            { "UI_Text3", &RE::RTTI::UI_Text3, 1, true, false, 0x32E9CE3A2BB602A8, 0x32E9CE3A2BB602A8 },
            { "UI_bannerEntry", &RE::RTTI::UI_bannerEntry, 1, true, false, 0x2A20A0649939AAEA, 0x2A20A0649939AAEA },
            { "UI_bar", &RE::RTTI::UI_bar, 1, true, false, 0xEC7AFB3A7865C101, 0xEC7AFB3A7865C101 },
            { "UI_bottomBar", &RE::RTTI::UI_bottomBar, 1, true, false, 0x488AF5F177796C98, 0x488AF5F177796C98 },
            { "UI_button2", &RE::RTTI::UI_button2, 1, true, false, 0xB07BF6D08975E89E, 0xB07BF6D08975E89E },
            { "UI_detailsPage", &RE::RTTI::UI_detailsPage, 1, true, false, 0x47A02D09A03397F9, 0x47A02D09A03397F9 },
            { "UI_detailsPage__OnSale", &RE::RTTI::UI_detailsPage__OnSale, 1, true, false, 0xB9B2768091E4BAC5, 0xB9B2768091E4BAC5 },
            { "UI_element", &RE::RTTI::UI_element, 1, true, false, 0x3CB7CBC686159934, 0x3CB7CBC686159934 },
            { "UI_element2", &RE::RTTI::UI_element2, 1, true, false, 0xB3741C54F50323E2, 0xB3741C54F50323E2 },
            { "UI_homePage", &RE::RTTI::UI_homePage, 1, true, false, 0x60C4EC2B6164AF50, 0x60C4EC2B6164AF50 },
            { "UI_image", &RE::RTTI::UI_image, 1, true, false, 0x3A6F47F81513FAF1, 0x3A6F47F81513FAF1 },
            { "UI_image2", &RE::RTTI::UI_image2, 1, true, false, 0xE41AC18B8AD25269, 0xE41AC18B8AD25269 },
            { "UI_image3", &RE::RTTI::UI_image3, 1, true, false, 0xDD24468B875BE83E, 0xDD24468B875BE83E },
            { "UI_listEntry", &RE::RTTI::UI_listEntry, 1, true, false, 0xBDB3EEBB852D2CD8, 0xBDB3EEBB852D2CD8 },
            { "UI_listEntry__OnSale", &RE::RTTI::UI_listEntry__OnSale, 1, true, false, 0x25F0D595E050026C, 0x25F0D595E050026C },
            { "UI_page", &RE::RTTI::UI_page, 1, true, false, 0x3C740A48A849F0BF, 0x3C740A48A849F0BF },
            { "UI_tag", &RE::RTTI::UI_tag, 1, true, false, 0x6C5A4FE75516D524, 0x6C5A4FE75516D524 },
            { "UI_topBar", &RE::RTTI::UI_topBar, 1, true, false, 0xE9857D39C690ADB0, 0xE9857D39C690ADB0 },
            { "ViewAllEntry", &RE::RTTI::ViewAllEntry, 1, true, false, 0x46D44C71A469540D, 0x46D44C71A469540D },
            { "__CreationsDownloadFailedCallback", &RE::RTTI::__CreationsDownloadFailedCallback, 1, true, false, 0xCA94057A439AD958, 0xCA94057A439AD958 },
            { "__LoadGameInactiveContentCallBack", &RE::RTTI::__LoadGameInactiveContentCallBack, 1, true, false, 0x0110A7C209B029C9, 0x0110A7C209B029C9 },
            { "__LoadGameMissingContentDownloadCallBack", &RE::RTTI::__LoadGameMissingContentDownloadCallBack, 1, true, false, 0x3FEC026FCD888CF8, 0x3FEC026FCD888CF8 },
            { "__LoadGameUnrecognizedContentCallBack", &RE::RTTI::__LoadGameUnrecognizedContentCallBack, 1, true, false, 0xCBD165E8A5459EE7, 0xCBD165E8A5459EE7 },
            { "_lambda_008fde1d84668ef9c1f829d801649a3a_", &RE::RTTI::_lambda_008fde1d84668ef9c1f829d801649a3a_, 1, true, false, 0x1E5CF49B17BFADA7, 0x1E5CF49B17BFADA7 },
            { "_lambda_011e18ed6303dee988fa3bd3cbcd3f6c_", &RE::RTTI::_lambda_011e18ed6303dee988fa3bd3cbcd3f6c_, 1, true, false, 0x53E38C0F2CBC3AD8, 0x53E38C0F2CBC3AD8 },
            { "_lambda_036154eed72d9c42e5223ffe217c5027_", &RE::RTTI::_lambda_036154eed72d9c42e5223ffe217c5027_, 1, true, false, 0x66CD70021BD83E32, 0x66CD70021BD83E32 },
            { "_lambda_04bc9a1c79420d36ffe38d26cfb5a23d_", &RE::RTTI::_lambda_04bc9a1c79420d36ffe38d26cfb5a23d_, 1, true, false, 0xDE618B886492FF97, 0xDE618B886492FF97 },
            { "_lambda_04f36db2968287a0c0d9e7d195a436aa_", &RE::RTTI::_lambda_04f36db2968287a0c0d9e7d195a436aa_, 1, true, false, 0x24BA851133BFDB20, 0x24BA851133BFDB20 },
            { "_lambda_06ccc8604b61f2cd09364280ed33d423_", &RE::RTTI::_lambda_06ccc8604b61f2cd09364280ed33d423_, 1, true, false, 0xFD599CB718359F1A, 0x84C42BB8D991706E },
            { "_lambda_06f857225a9ce0a5950eb677f7c96397_", &RE::RTTI::_lambda_06f857225a9ce0a5950eb677f7c96397_, 1, true, false, 0xDC284E5E177591FF, 0xB34A13FCCE27DBC8 },
            { "_lambda_083c30257708d30f3b4e892262822c5d_", &RE::RTTI::_lambda_083c30257708d30f3b4e892262822c5d_, 1, true, false, 0x74A2E437892D51F1, 0x74A2E437892D51F1 },
            { "_lambda_08422ee4392915c7c003e4c081005e41_", &RE::RTTI::_lambda_08422ee4392915c7c003e4c081005e41_, 1, true, false, 0x0D1F02A6A9BE46F6, 0x931914EE977AB250 },
            { "_lambda_0a603243aa86bc7d99aec086fc12477d_", &RE::RTTI::_lambda_0a603243aa86bc7d99aec086fc12477d_, 1, true, false, 0x98A4B95405E78FEF, 0x98A4B95405E78FEF },
            { "_lambda_0b696036bcf09b35e00412b9076af511_", &RE::RTTI::_lambda_0b696036bcf09b35e00412b9076af511_, 1, true, false, 0x1B65CB07417B7A27, 0xC7846B94F91802BE },
            { "_lambda_0c648407e70a9229a1b3ce9d97bcca04_", &RE::RTTI::_lambda_0c648407e70a9229a1b3ce9d97bcca04_, 1, true, false, 0x37EA94CAD5453765, 0x37EA94CAD5453765 },
            { "_lambda_0cc9652def244a4093a71591aa9120e1_", &RE::RTTI::_lambda_0cc9652def244a4093a71591aa9120e1_, 1, true, false, 0xC197E34CBD93DFA1, 0xC197E34CBD93DFA1 },
            { "_lambda_0d571499518f8715e82f53b46306a92d_", &RE::RTTI::_lambda_0d571499518f8715e82f53b46306a92d_, 1, true, false, 0xAC0B294736890B13, 0xAC0B294736890B13 },
            { "_lambda_0d647bc13e26d9419e3ed1db221128fc_", &RE::RTTI::_lambda_0d647bc13e26d9419e3ed1db221128fc_, 1, true, false, 0xB005A2F850124734, 0xB005A2F850124734 },
            { "_lambda_0e231cd8cf900bd09dcd943935073dd3_", &RE::RTTI::_lambda_0e231cd8cf900bd09dcd943935073dd3_, 1, true, false, 0x34244D8ECAC4A3CF, 0x34244D8ECAC4A3CF },
            { "_lambda_11e2f218445018748c5c4bd3b8b32b50_", &RE::RTTI::_lambda_11e2f218445018748c5c4bd3b8b32b50_, 1, true, false, 0x005A80A0E623A9AE, 0xE21F1680AE21DEEE },
            { "_lambda_144ffffc8e14915638c4e049017fbe02_", &RE::RTTI::_lambda_144ffffc8e14915638c4e049017fbe02_, 1, true, false, 0x3B499D7FBBE5E3DD, 0x3B499D7FBBE5E3DD },
            { "_lambda_1cd32f9343b5f37c119927f1eac85d05_", &RE::RTTI::_lambda_1cd32f9343b5f37c119927f1eac85d05_, 1, true, false, 0x2FC87282B9DF3E26, 0x3482842DDA5BF325 },
            { "_lambda_1eb68865f5ae85d9c18376aaed880fa6_", &RE::RTTI::_lambda_1eb68865f5ae85d9c18376aaed880fa6_, 1, true, false, 0xA062ECB2A8A716EB, 0xD478AF32AC4D042F },
            { "_lambda_2282775779d2ceb8aa2957183e4abdd3_", &RE::RTTI::_lambda_2282775779d2ceb8aa2957183e4abdd3_, 1, true, false, 0xD00676EB716C2D73, 0xD00676EB716C2D73 },
            { "_lambda_22f0981d1513a8d820276f9cffe90da2_", &RE::RTTI::_lambda_22f0981d1513a8d820276f9cffe90da2_, 1, true, false, 0xCC4DE9BAFD1B231E, 0xCC4DE9BAFD1B231E },
            { "_lambda_23d324676b0d8e2ba7635d310c5354c1_", &RE::RTTI::_lambda_23d324676b0d8e2ba7635d310c5354c1_, 1, true, false, 0x54D8E4182915F5CF, 0x54D8E4182915F5CF },
            { "_lambda_24101325cc54bf1cb4d42a0539f4477f_", &RE::RTTI::_lambda_24101325cc54bf1cb4d42a0539f4477f_, 1, true, false, 0x2AFFC1805F8225F8, 0x2AFFC1805F8225F8 },
            { "_lambda_251388fb3230f29c41fffc8873556525_", &RE::RTTI::_lambda_251388fb3230f29c41fffc8873556525_, 1, true, false, 0xA28BDD5DBF6688A4, 0xA28BDD5DBF6688A4 },
            { "_lambda_26a0191fef85414916d1091214d41a12_", &RE::RTTI::_lambda_26a0191fef85414916d1091214d41a12_, 1, true, false, 0x6FE2F111CAD0FF69, 0x6FE2F111CAD0FF69 },
            { "_lambda_2d8aa9f06e0fc7869cc0369a57b2b5b3_", &RE::RTTI::_lambda_2d8aa9f06e0fc7869cc0369a57b2b5b3_, 1, true, false, 0xBEDF9A55BD43E4CD, 0x15DCD63AAEF97474 },
            { "_lambda_2fb3c22ae0ee0fad541140d4c38cbdaa_", &RE::RTTI::_lambda_2fb3c22ae0ee0fad541140d4c38cbdaa_, 1, true, false, 0x6F8106F069362310, 0x6F8106F069362310 },
            { "_lambda_31775e06b920ad1b582539d24ced1364_", &RE::RTTI::_lambda_31775e06b920ad1b582539d24ced1364_, 1, true, false, 0x67B98CB25FE5504C, 0x67B98CB25FE5504C },
            { "_lambda_341b1c9d0e86cae838e573fdd1bf7c90_", &RE::RTTI::_lambda_341b1c9d0e86cae838e573fdd1bf7c90_, 1, true, false, 0xF5B448D82A810415, 0xF5B448D82A810415 },
            { "_lambda_356e13d31b5385eb982268ef318f9b2c_", &RE::RTTI::_lambda_356e13d31b5385eb982268ef318f9b2c_, 1, true, false, 0x234FA5AEB9B58516, 0x234FA5AEB9B58516 },
            { "_lambda_3f72cc610160381ccdd158818d8dba86_", &RE::RTTI::_lambda_3f72cc610160381ccdd158818d8dba86_, 1, true, false, 0xD4A7379072C94101, 0xD4A7379072C94101 },
            { "_lambda_4075fa8302de1e15b3d9edc4d45e176e_", &RE::RTTI::_lambda_4075fa8302de1e15b3d9edc4d45e176e_, 1, true, false, 0x6249186CFF9917E1, 0xF395E888D012CF6E },
            { "_lambda_4184050498090430133fbc8cba7aea38_", &RE::RTTI::_lambda_4184050498090430133fbc8cba7aea38_, 1, true, false, 0xBC342E0C2EB1251F, 0xBC342E0C2EB1251F },
            { "_lambda_43358c48c03afe7a813de37c254a03ae_", &RE::RTTI::_lambda_43358c48c03afe7a813de37c254a03ae_, 1, true, false, 0xFD87BC9EF49B4ECE, 0xCE5658722C87590E },
            { "_lambda_47bbc02a55c6baf7560ded9db57f22b2_", &RE::RTTI::_lambda_47bbc02a55c6baf7560ded9db57f22b2_, 1, true, false, 0xF8BB48F96D1F606A, 0xF9A4EDB08C068191 },
            { "_lambda_48f7f62bb71b9cf635717813a4b7f9af_", &RE::RTTI::_lambda_48f7f62bb71b9cf635717813a4b7f9af_, 1, true, false, 0x25383518B05D9BA1, 0x25383518B05D9BA1 },
            { "_lambda_49b3d363b60e5f92a362641f164455c3_", &RE::RTTI::_lambda_49b3d363b60e5f92a362641f164455c3_, 1, true, false, 0xB6B1D0C94AA479D4, 0xB6B1D0C94AA479D4 },
            { "_lambda_4b7cf2aed8fefcef307916bb669dedaf_", &RE::RTTI::_lambda_4b7cf2aed8fefcef307916bb669dedaf_, 1, true, false, 0x1D61C636BAC0F30D, 0x1D61C636BAC0F30D },
            { "_lambda_4dd7a6596bce9cc88314cc1ff96854d4_", &RE::RTTI::_lambda_4dd7a6596bce9cc88314cc1ff96854d4_, 1, true, false, 0xCF721DF40902571D, 0x50685164C34DC4E7 },
            { "_lambda_4f8c87c30cb7e2da6aa980a61d31bbcb_", &RE::RTTI::_lambda_4f8c87c30cb7e2da6aa980a61d31bbcb_, 1, true, false, 0xA00D258562CD7367, 0xA00D258562CD7367 },
            { "_lambda_557b40f586b94fbf09a5bf079a199c6b_", &RE::RTTI::_lambda_557b40f586b94fbf09a5bf079a199c6b_, 1, true, false, 0xEF685E355B4C2864, 0xEF685E355B4C2864 },
            { "_lambda_558dbc05176e681898996975ea8f068c_", &RE::RTTI::_lambda_558dbc05176e681898996975ea8f068c_, 1, true, false, 0x252CE75E61E9EAA2, 0x252CE75E61E9EAA2 },
            { "_lambda_5729da4102f30924e33327a97707da7d_", &RE::RTTI::_lambda_5729da4102f30924e33327a97707da7d_, 1, true, false, 0xB8A585BA1BDF706E, 0xABEC61CE9D6AB324 },
            { "_lambda_5745a6f5aa7c37155a76c02c085037fc_", &RE::RTTI::_lambda_5745a6f5aa7c37155a76c02c085037fc_, 1, true, false, 0x08C66FE2FD8D074F, 0x08C66FE2FD8D074F },
            { "_lambda_589b696ed2fa73e07b860838e0f4d99b_", &RE::RTTI::_lambda_589b696ed2fa73e07b860838e0f4d99b_, 1, true, false, 0x40C1C44CF37598A6, 0x40C1C44CF37598A6 },
            { "_lambda_5a67fc8c4a3697b97361d7f4604dcefc_", &RE::RTTI::_lambda_5a67fc8c4a3697b97361d7f4604dcefc_, 1, true, false, 0xD86071F3E540F482, 0xD86071F3E540F482 },
            { "_lambda_5a6d5e684335a9749d3ac5587cc8a2fd_", &RE::RTTI::_lambda_5a6d5e684335a9749d3ac5587cc8a2fd_, 1, true, false, 0x0029D4975D83386D, 0x0029D4975D83386D },
            { "_lambda_5ac578ce8ceba394a085771ae82195a7_", &RE::RTTI::_lambda_5ac578ce8ceba394a085771ae82195a7_, 1, true, false, 0x0F02CD2F8FC3FD6B, 0x198D987172CB370E },
            { "_lambda_5bf28152be4cdf3664be1ebf94acd6a9_", &RE::RTTI::_lambda_5bf28152be4cdf3664be1ebf94acd6a9_, 1, true, false, 0xB1C5BB6C46EDED09, 0xB1C5BB6C46EDED09 },
            { "_lambda_656b621cf6ae8cbbc1a7618a10febb60_", &RE::RTTI::_lambda_656b621cf6ae8cbbc1a7618a10febb60_, 1, true, false, 0xDB62CCB12861B663, 0xE7F0AFCBCAE213D7 },
            { "_lambda_6a0c3a393c69013088aad0e7095ccab0_", &RE::RTTI::_lambda_6a0c3a393c69013088aad0e7095ccab0_, 1, true, false, 0xF9978D3D009CEF2D, 0xF9978D3D009CEF2D },
            { "_lambda_6ac90b518bffa21d659a446523df54bd_", &RE::RTTI::_lambda_6ac90b518bffa21d659a446523df54bd_, 1, true, false, 0x4BF3732EC62DBDFE, 0x4BF3732EC62DBDFE },
            { "_lambda_71570db2fcdc81ff43c1736ad78c0cd7_", &RE::RTTI::_lambda_71570db2fcdc81ff43c1736ad78c0cd7_, 1, true, false, 0x28641D931F73976C, 0xF05C81AA14F3958B },
            { "_lambda_74d989c5e6c5291c3c2a6d515570cb1b_", &RE::RTTI::_lambda_74d989c5e6c5291c3c2a6d515570cb1b_, 1, true, false, 0x44C8435894695F4A, 0x44C8435894695F4A },
            { "_lambda_76fd139a63c08fa7953b7c80c80bb207_", &RE::RTTI::_lambda_76fd139a63c08fa7953b7c80c80bb207_, 1, true, false, 0x98368615E9F1D86B, 0x416DECEFBBF76640 },
            { "_lambda_79b7d5fdb0dd2e4d2d9bae064ef3c72a_", &RE::RTTI::_lambda_79b7d5fdb0dd2e4d2d9bae064ef3c72a_, 1, true, false, 0xB8F9654A66209CD4, 0xB8F9654A66209CD4 },
            { "_lambda_7e797499a3aaa644f320fbaa5acc2e01_", &RE::RTTI::_lambda_7e797499a3aaa644f320fbaa5acc2e01_, 1, true, false, 0xDC0689B9CB7B3406, 0xF6B282BA64A0BE92 },
            { "_lambda_82864f39968bae662e113e8a955cf7ee_", &RE::RTTI::_lambda_82864f39968bae662e113e8a955cf7ee_, 1, true, false, 0x04B403D8C3E79873, 0x5FFA9CB30C72760C },
            { "_lambda_830e43bc1c5da115f8fd2b8b993d5848_", &RE::RTTI::_lambda_830e43bc1c5da115f8fd2b8b993d5848_, 1, true, false, 0x4A01E44A231E4738, 0x4A01E44A231E4738 },
            { "_lambda_85b754086fa1198379c27d253847d508_", &RE::RTTI::_lambda_85b754086fa1198379c27d253847d508_, 1, true, false, 0x71DAF1FFBEBB1507, 0x71DAF1FFBEBB1507 },
            { "_lambda_8605220698b359760e63c3af1e046120_", &RE::RTTI::_lambda_8605220698b359760e63c3af1e046120_, 1, true, false, 0x4886D191240B64CF, 0x4886D191240B64CF },
            { "_lambda_898c6c168e279f373b2c8ce5205111b5_", &RE::RTTI::_lambda_898c6c168e279f373b2c8ce5205111b5_, 1, true, false, 0x467D19972B3ABAA2, 0x467D19972B3ABAA2 },
            { "_lambda_8e1f1817f98de2119c5daf8e537fbfc5_", &RE::RTTI::_lambda_8e1f1817f98de2119c5daf8e537fbfc5_, 1, true, false, 0x083B255B9654F5A2, 0x8BCBC9B74AE5D6C9 },
            { "_lambda_8ec73def180e9ad3385a243423aa86d9_", &RE::RTTI::_lambda_8ec73def180e9ad3385a243423aa86d9_, 1, true, false, 0xB565605223D16F75, 0xB0F07B80A86FEA8B },
            { "_lambda_9690aee82f45e0651d4e992548555a6c_", &RE::RTTI::_lambda_9690aee82f45e0651d4e992548555a6c_, 1, true, false, 0x4685B9BC7B2DEC15, 0x31E9A45D5061D0DB },
            { "_lambda_978129fbe358cfd9f398926944e44ee0_", &RE::RTTI::_lambda_978129fbe358cfd9f398926944e44ee0_, 1, true, false, 0xC34242FAD1E23B8B, 0xEEC6D5A13489D688 },
            { "_lambda_97bc35a1ba2ee23c2af7169581b29e77_", &RE::RTTI::_lambda_97bc35a1ba2ee23c2af7169581b29e77_, 1, true, false, 0x7DEFB8CDA51F12FD, 0x7DEFB8CDA51F12FD },
            { "_lambda_983460786c90069a37842147b2ff4c60_", &RE::RTTI::_lambda_983460786c90069a37842147b2ff4c60_, 1, true, false, 0x471493BB07763E11, 0x471493BB07763E11 },
            { "_lambda_9c9513acee83105d52dafa92ec70d9fe_", &RE::RTTI::_lambda_9c9513acee83105d52dafa92ec70d9fe_, 1, true, false, 0xFC7577A42C6CB91F, 0x657F40068F21B127 },
            { "_lambda_a1ccfda597b38fb51a8b95f820d79bbc_", &RE::RTTI::_lambda_a1ccfda597b38fb51a8b95f820d79bbc_, 1, true, false, 0x644958CC4238A4CC, 0x644958CC4238A4CC },
            { "_lambda_a7a558bcbf84466d538f532fa9386187_", &RE::RTTI::_lambda_a7a558bcbf84466d538f532fa9386187_, 1, true, false, 0xC0C83756D2109B64, 0xC0C83756D2109B64 },
            { "_lambda_a7b519e40e2a05bcf6ef35a61fc14e64_", &RE::RTTI::_lambda_a7b519e40e2a05bcf6ef35a61fc14e64_, 1, true, false, 0x1540FCE15CB0B403, 0x1540FCE15CB0B403 },
            { "_lambda_ab5efb8906332359f1bf97b10215fa1d_", &RE::RTTI::_lambda_ab5efb8906332359f1bf97b10215fa1d_, 1, true, false, 0xFF1D9BDE339D5ED0, 0xFF1D9BDE339D5ED0 },
            { "_lambda_b2ed23b10d46bbc149572a2e7226f03f_", &RE::RTTI::_lambda_b2ed23b10d46bbc149572a2e7226f03f_, 1, true, false, 0x03A29D975517C7B9, 0x03A29D975517C7B9 },
            { "_lambda_b4c5b0b43adc9175cc4e5b0308e10dbd_", &RE::RTTI::_lambda_b4c5b0b43adc9175cc4e5b0308e10dbd_, 1, true, false, 0xA44616945104E597, 0xA44616945104E597 },
            { "_lambda_b9adcb3fa9d46b9c5968c6e8e692b2a7_", &RE::RTTI::_lambda_b9adcb3fa9d46b9c5968c6e8e692b2a7_, 1, true, false, 0x863C269E678C48D7, 0x8374FAF9CBECDFDC },
            { "_lambda_bd4587c5bcdedc284e65124eb2a89b37_", &RE::RTTI::_lambda_bd4587c5bcdedc284e65124eb2a89b37_, 1, true, false, 0xDE936ED45B9D16E6, 0xDE936ED45B9D16E6 },
            { "_lambda_bdc90a1f2ded0bb10cb0ca84e1e02309_", &RE::RTTI::_lambda_bdc90a1f2ded0bb10cb0ca84e1e02309_, 1, true, false, 0x91E6E6EDAF88780B, 0x91E6E6EDAF88780B },
            { "_lambda_bf6fca9bd34847c8454f6faee1131438_", &RE::RTTI::_lambda_bf6fca9bd34847c8454f6faee1131438_, 1, true, false, 0xA1A7436B7D6E3ABC, 0xA1A7436B7D6E3ABC },
            { "_lambda_bfb1ab4e1b67fe4917494ce948904dda_", &RE::RTTI::_lambda_bfb1ab4e1b67fe4917494ce948904dda_, 1, true, false, 0x4842CA458B4B0776, 0x4842CA458B4B0776 },
            { "_lambda_c4992977bc83d23dd7ddc83777ebf0f9_", &RE::RTTI::_lambda_c4992977bc83d23dd7ddc83777ebf0f9_, 1, true, false, 0x977A60D2DB7F1048, 0x977A60D2DB7F1048 },
            { "_lambda_ca385279841a02d7bffb4b6fcea423c0_", &RE::RTTI::_lambda_ca385279841a02d7bffb4b6fcea423c0_, 1, true, false, 0xA303873B4096FEFB, 0xA303873B4096FEFB },
            { "_lambda_ccdee52e23905567280fdb6afe3f9ae6_", &RE::RTTI::_lambda_ccdee52e23905567280fdb6afe3f9ae6_, 1, true, false, 0x527C496FBB6B4BC4, 0x527C496FBB6B4BC4 },
            { "_lambda_ce84d1b1210185931541728085d0d1ea_", &RE::RTTI::_lambda_ce84d1b1210185931541728085d0d1ea_, 1, true, false, 0x411F1BF55A17A362, 0xCDA6A0D4E5787148 },
            { "_lambda_d07cb6c2f5ce4c327a90d2b0288f0754_", &RE::RTTI::_lambda_d07cb6c2f5ce4c327a90d2b0288f0754_, 1, true, false, 0xA9D8AF116C4C4508, 0xA9D8AF116C4C4508 },
            { "_lambda_d2074e2e2dcc63a4a937e73f1825d524_", &RE::RTTI::_lambda_d2074e2e2dcc63a4a937e73f1825d524_, 1, true, false, 0x8E101124ABE581F8, 0xC734756F196B6E1F },
            { "_lambda_d2c774bcda7859add07b8ed7e6680145_", &RE::RTTI::_lambda_d2c774bcda7859add07b8ed7e6680145_, 1, true, false, 0x76C434C6AFEA9012, 0x76C434C6AFEA9012 },
            { "_lambda_d72033449d9173136745a0e5ecb5b47c_", &RE::RTTI::_lambda_d72033449d9173136745a0e5ecb5b47c_, 1, true, false, 0x78AA9A89EE35E4A3, 0x78AA9A89EE35E4A3 },
            { "_lambda_d7cc8a6cdaf1b55bd6617ea9734c8fc7_", &RE::RTTI::_lambda_d7cc8a6cdaf1b55bd6617ea9734c8fc7_, 1, true, false, 0x236C9BFE260624A2, 0x781C3D63FE521415 },
            { "_lambda_d82724c8e790e27a839a27bb49b5c3a0_", &RE::RTTI::_lambda_d82724c8e790e27a839a27bb49b5c3a0_, 1, true, false, 0x55E968D52BBD7186, 0x1F85034B86CABF0E },
            { "_lambda_d87e5165e8580a06382cfba18d28ca5f_", &RE::RTTI::_lambda_d87e5165e8580a06382cfba18d28ca5f_, 1, true, false, 0xE28DDBCE5C389B7E, 0xE28DDBCE5C389B7E },
            { "_lambda_d9e02414e44a94b65e1e25b47f6a7105_", &RE::RTTI::_lambda_d9e02414e44a94b65e1e25b47f6a7105_, 1, true, false, 0xC7D90E0BAD66599B, 0xB5015667F48B17A3 },
            { "_lambda_da11243bc8d0ec6088f45955fb3b82a8_", &RE::RTTI::_lambda_da11243bc8d0ec6088f45955fb3b82a8_, 1, true, false, 0x8B4CFFBB81D4079C, 0x66987B7AADF7BDEA },
            { "_lambda_dc2c6e289b47090a5dc26099a3758499_", &RE::RTTI::_lambda_dc2c6e289b47090a5dc26099a3758499_, 1, true, false, 0xB7435FBE78000CDA, 0xB7435FBE78000CDA },
            { "_lambda_dcc72c94beace030fae718713f8d3938_", &RE::RTTI::_lambda_dcc72c94beace030fae718713f8d3938_, 1, true, false, 0x52687F7F9CE6C101, 0x52687F7F9CE6C101 },
            { "_lambda_e1e78b59aa2a660451ef6ed324ed15f0_", &RE::RTTI::_lambda_e1e78b59aa2a660451ef6ed324ed15f0_, 1, true, false, 0x0EAE0667A8CE7684, 0x7BFD4C4E555998D0 },
            { "_lambda_e4fda6aeb66b3da57169d17e0646ecc6_", &RE::RTTI::_lambda_e4fda6aeb66b3da57169d17e0646ecc6_, 1, true, false, 0x46EF52F0134F77DD, 0xB878F7CA5B4E0A53 },
            { "_lambda_e5160444bbbf3f7e492a93518625ff6e_", &RE::RTTI::_lambda_e5160444bbbf3f7e492a93518625ff6e_, 1, true, false, 0x567B06BE54BA4943, 0x1172954E1408F0A2 },
            { "_lambda_e53e2dfdf6ed0c2ab87005fa9dbbe60e_", &RE::RTTI::_lambda_e53e2dfdf6ed0c2ab87005fa9dbbe60e_, 1, true, false, 0xECB59301CF266F7E, 0xAC18B16A837ABA19 },
            { "_lambda_e646e131293167726b75a58790a76ead_", &RE::RTTI::_lambda_e646e131293167726b75a58790a76ead_, 1, true, false, 0x88585D288C81D88B, 0x88585D288C81D88B },
            { "_lambda_e6c73e78bebc5eef6f32d9f780dca163_", &RE::RTTI::_lambda_e6c73e78bebc5eef6f32d9f780dca163_, 1, true, false, 0x8EFD7A0FB510A939, 0x8EFD7A0FB510A939 },
            { "_lambda_eb57f6243b870ea53db33c15a455940e_", &RE::RTTI::_lambda_eb57f6243b870ea53db33c15a455940e_, 1, true, false, 0x79D48C9F80079676, 0x79D48C9F80079676 },
            { "_lambda_ed12f3f97c740fc4efe6fbad43373cdf_", &RE::RTTI::_lambda_ed12f3f97c740fc4efe6fbad43373cdf_, 1, true, false, 0x40DA25EC6D4F03DF, 0x40DA25EC6D4F03DF },
            { "_lambda_ef677c0df20d0fcf4c78ef59e904ae93_", &RE::RTTI::_lambda_ef677c0df20d0fcf4c78ef59e904ae93_, 1, true, false, 0x2F824C602E4E6523, 0x73A17891FA7E15B2 },
            { "_lambda_f03ae36efa0165293925fdd557305a4e_", &RE::RTTI::_lambda_f03ae36efa0165293925fdd557305a4e_, 1, true, false, 0x19E59D7D5C01A9D8, 0xCDAB603D1605DECC },
            { "_lambda_f0df72efa3b74284f064342daac2cf7c_", &RE::RTTI::_lambda_f0df72efa3b74284f064342daac2cf7c_, 1, true, false, 0x17D58287A4FA71DF, 0x17D58287A4FA71DF },
            { "_lambda_f2a8230235878cd03857530120e35eb2_", &RE::RTTI::_lambda_f2a8230235878cd03857530120e35eb2_, 1, true, false, 0x8F7FD6DAB6B94AC9, 0x8F7FD6DAB6B94AC9 },
            { "_lambda_f3458bcf960f29d5e9af3c96a2edac0e_", &RE::RTTI::_lambda_f3458bcf960f29d5e9af3c96a2edac0e_, 1, true, false, 0x79D99370A1D37BAE, 0x79D99370A1D37BAE },
            { "_lambda_f67d2e4b9f179e0a530f70aea2df6d2f_", &RE::RTTI::_lambda_f67d2e4b9f179e0a530f70aea2df6d2f_, 1, true, false, 0xFE3D07BF5324AD13, 0xFE3D07BF5324AD13 },
            { "_lambda_f6bd26ddceb840598640cf65f8effa1c_", &RE::RTTI::_lambda_f6bd26ddceb840598640cf65f8effa1c_, 1, true, false, 0x45329982131FF8BD, 0x956A91ABF19D7DCF },
            { "_lambda_f9fed838dd5c57d1ab73ed7dfab6f2b4_", &RE::RTTI::_lambda_f9fed838dd5c57d1ab73ed7dfab6f2b4_, 1, true, false, 0xE75A08AD580C632D, 0xE75A08AD580C632D },
            { "_lambda_fcbbb3b4fd739755f58a9a2d51b0535b_", &RE::RTTI::_lambda_fcbbb3b4fd739755f58a9a2d51b0535b_, 1, true, false, 0xC98937759EBC2056, 0xD6B3D4B9E0D4AF74 },
            { "_lambda_ff26ef2c8de59f0e95bcb7d77631d366_", &RE::RTTI::_lambda_ff26ef2c8de59f0e95bcb7d77631d366_, 1, true, false, 0x66BC21F6156D0866, 0x66BC21F6156D0866 },
            { "allCreationsDownloadedCallback", &RE::RTTI::allCreationsDownloadedCallback, 1, true, false, 0xD4A89CCD064763A5, 0xD4A89CCD064763A5 },
            { "bnet__Callback_bnet__Telemetry__EventResponse_bnet__HttpResponseInfo_",
                &RE::RTTI::bnet__Callback_bnet__Telemetry__EventResponse_bnet__HttpResponseInfo_,
                1,
                true,
                false,
                0xFD8339EF114F1467,
                0xFD8339EF114F1467 },
            { "bnet__Callback_bnet__UniquePtr_bnet__Mods__Bundle__bnet__HttpResponseInfo_",
                &RE::RTTI::bnet__Callback_bnet__UniquePtr_bnet__Mods__Bundle__bnet__HttpResponseInfo_,
                1,
                true,
                false,
                0xE406D350CA00192E,
                0xE406D350CA00192E },
            { "bnet__Callback_bnet__UniquePtr_bnet__Mods__Collection__bnet__HttpResponseInfo_",
                &RE::RTTI::bnet__Callback_bnet__UniquePtr_bnet__Mods__Collection__bnet__HttpResponseInfo_,
                1,
                true,
                false,
                0x615255F1CC29901A,
                0x615255F1CC29901A },
            { "bnet__Callback_bnet__UniquePtr_bnet__Mods__Content__bnet__HttpResponseInfo_",
                &RE::RTTI::bnet__Callback_bnet__UniquePtr_bnet__Mods__Content__bnet__HttpResponseInfo_,
                1,
                true,
                false,
                0x2F74E81CBC5DEAB9,
                0x2F74E81CBC5DEAB9 },
            { "bnet__Callback_bnet__UniquePtr_bnet__Mods__GetCuratedListResponse__bnet__HttpResponseInfo_",
                &RE::RTTI::bnet__Callback_bnet__UniquePtr_bnet__Mods__GetCuratedListResponse__bnet__HttpResponseInfo_,
                1,
                true,
                false,
                0x349F4D2DD5D2D67B,
                0x349F4D2DD5D2D67B },
            { "bnet__Callback_bnet__UniquePtr_bnet__Mods__ListBundlesResponse__bnet__HttpResponseInfo_",
                &RE::RTTI::bnet__Callback_bnet__UniquePtr_bnet__Mods__ListBundlesResponse__bnet__HttpResponseInfo_,
                1,
                true,
                false,
                0x656A5C574F8862E2,
                0x656A5C574F8862E2 },
            { "bnet__Callback_bnet__UniquePtr_bnet__Mods__ListCategoriesResponse__bnet__HttpResponseInfo_",
                &RE::RTTI::bnet__Callback_bnet__UniquePtr_bnet__Mods__ListCategoriesResponse__bnet__HttpResponseInfo_,
                1,
                true,
                false,
                0x25DF142C8AB4DCD1,
                0x25DF142C8AB4DCD1 },
            { "bnet__Callback_bnet__UniquePtr_bnet__Mods__ListCollectionResponse__bnet__HttpResponseInfo_",
                &RE::RTTI::bnet__Callback_bnet__UniquePtr_bnet__Mods__ListCollectionResponse__bnet__HttpResponseInfo_,
                1,
                true,
                false,
                0x57AE32E6690B07A5,
                0x57AE32E6690B07A5 },
            { "bnet__Callback_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_",
                &RE::RTTI::bnet__Callback_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_,
                1,
                true,
                false,
                0xFC7C37EEB0E0C272,
                0xFC7C37EEB0E0C272 },
            { "bnet__Callback_bnet__UniquePtr_bnet__Mods__MultipartUploadSession__bnet__HttpResponseInfo_",
                &RE::RTTI::bnet__Callback_bnet__UniquePtr_bnet__Mods__MultipartUploadSession__bnet__HttpResponseInfo_,
                1,
                true,
                false,
                0xE02AB7A5778BEF19,
                0xE02AB7A5778BEF19 },
            { "bnet__Callback_bnet__UniquePtr_bnet__Mods__ReleaseNote__bnet__HttpResponseInfo_",
                &RE::RTTI::bnet__Callback_bnet__UniquePtr_bnet__Mods__ReleaseNote__bnet__HttpResponseInfo_,
                1,
                true,
                false,
                0x229E5BFF1E5647D1,
                0x229E5BFF1E5647D1 },
            { "bnet__Callback_bnet__UniquePtr_bnet__Mods__SearchCuratedListsResponse__bnet__HttpResponseInfo_",
                &RE::RTTI::bnet__Callback_bnet__UniquePtr_bnet__Mods__SearchCuratedListsResponse__bnet__HttpResponseInfo_,
                1,
                true,
                false,
                0xA6D0E79D5BCF27A2,
                0xA6D0E79D5BCF27A2 },
            { "bnet__Callback_bnet__UniquePtr_bnet__Wallet__PurchasePreviewResult__bnet__HttpResponseInfo_",
                &RE::RTTI::bnet__Callback_bnet__UniquePtr_bnet__Wallet__PurchasePreviewResult__bnet__HttpResponseInfo_,
                1,
                true,
                false,
                0xF90E6CE1C8FC90DC,
                0xF90E6CE1C8FC90DC },
            { "bnet__Callback_bnet__UniquePtr_bnet__impl__FixedVector_bnet__Legal__DocumentResult_5_1_1_bnet__impl__StdAllocator_bnet__Legal__DocumentResult____bnet__Legal__"
              "AcceptDocumentsStatus_",
                &RE::RTTI::
                    bnet__Callback_bnet__UniquePtr_bnet__impl__FixedVector_bnet__Legal__DocumentResult_5_1_1_bnet__impl__StdAllocator_bnet__Legal__DocumentResult____bnet__Legal__AcceptDocumentsStatus_,
                1,
                true,
                false,
                0xDFAD3A5A7DB180C9,
                0xDFAD3A5A7DB180C9 },
            { "bnet__Callback_bnet__UniquePtr_bnet__impl__FixedVector_bnet__Legal__Document_5_1_1_bnet__impl__StdAllocator_bnet__Legal__Document____bnet__HttpResponseInfo_",
                &RE::RTTI::
                    bnet__Callback_bnet__UniquePtr_bnet__impl__FixedVector_bnet__Legal__Document_5_1_1_bnet__impl__StdAllocator_bnet__Legal__Document____bnet__HttpResponseInfo_,
                1,
                true,
                false,
                0xF785D61C78FC75B7,
                0xF785D61C78FC75B7 },
            { "bnet__Callback_bnet__impl__FixedString_2048_1_1_bnet__impl__StdAllocator_char___bnet__HttpResponseInfo_",
                &RE::RTTI::bnet__Callback_bnet__impl__FixedString_2048_1_1_bnet__impl__StdAllocator_char___bnet__HttpResponseInfo_,
                1,
                true,
                false,
                0x1D9C35802B6D482E,
                0x1D9C35802B6D482E },
            { "bnet__Callback_std__shared_ptr_bnet__ChunkUploadedResult__bnet__HttpResponseInfo_",
                &RE::RTTI::bnet__Callback_std__shared_ptr_bnet__ChunkUploadedResult__bnet__HttpResponseInfo_,
                1,
                true,
                false,
                0x207D8B3E238513CD,
                0x207D8B3E238513CD },
            { "bnet__Mods__BaseUpdatePreferenceInfo", &RE::RTTI::bnet__Mods__BaseUpdatePreferenceInfo, 1, true, false, 0xC9D2978A60868C77, 0xC9D2978A60868C77 },
            { "bnet__Mods__UpdateContentPreferenceInfo", &RE::RTTI::bnet__Mods__UpdateContentPreferenceInfo, 1, true, false, 0xACE80F3761B05CC9, 0xACE80F3761B05CC9 },
            { "bnet__detail__CallbackImpl_1_bnet__Telemetry__EventResponse_bnet__HttpResponseInfo_",
                &RE::RTTI::bnet__detail__CallbackImpl_1_bnet__Telemetry__EventResponse_bnet__HttpResponseInfo_,
                1,
                true,
                false,
                0x2920924E4E72CE7C,
                0x2920924E4E72CE7C },
            { "bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__Mods__Bundle__bnet__HttpResponseInfo_",
                &RE::RTTI::bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__Mods__Bundle__bnet__HttpResponseInfo_,
                1,
                true,
                false,
                0x5442357E083A8CCB,
                0x5442357E083A8CCB },
            { "bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__Mods__Collection__bnet__HttpResponseInfo_",
                &RE::RTTI::bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__Mods__Collection__bnet__HttpResponseInfo_,
                1,
                true,
                false,
                0xFA42F8EDED58B00F,
                0xFA42F8EDED58B00F },
            { "bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__Mods__Content__bnet__HttpResponseInfo_",
                &RE::RTTI::bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__Mods__Content__bnet__HttpResponseInfo_,
                1,
                true,
                false,
                0xA2992618B5C8B352,
                0xA2992618B5C8B352 },
            { "bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__Mods__GetCuratedListResponse__bnet__HttpResponseInfo_",
                &RE::RTTI::bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__Mods__GetCuratedListResponse__bnet__HttpResponseInfo_,
                1,
                true,
                false,
                0x7713670FF002D4B0,
                0x7713670FF002D4B0 },
            { "bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__Mods__ListBundlesResponse__bnet__HttpResponseInfo_",
                &RE::RTTI::bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__Mods__ListBundlesResponse__bnet__HttpResponseInfo_,
                1,
                true,
                false,
                0xF40E74415678DF9F,
                0xF40E74415678DF9F },
            { "bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__Mods__ListCategoriesResponse__bnet__HttpResponseInfo_",
                &RE::RTTI::bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__Mods__ListCategoriesResponse__bnet__HttpResponseInfo_,
                1,
                true,
                false,
                0xD71C2183D3E2C6CA,
                0xD71C2183D3E2C6CA },
            { "bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__Mods__ListCollectionResponse__bnet__HttpResponseInfo_",
                &RE::RTTI::bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__Mods__ListCollectionResponse__bnet__HttpResponseInfo_,
                1,
                true,
                false,
                0x91D306978BED9E16,
                0x91D306978BED9E16 },
            { "bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_",
                &RE::RTTI::bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_,
                1,
                true,
                false,
                0x0F54EC861EB101A7,
                0x0F54EC861EB101A7 },
            { "bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__Mods__MultipartUploadSession__bnet__HttpResponseInfo_",
                &RE::RTTI::bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__Mods__MultipartUploadSession__bnet__HttpResponseInfo_,
                1,
                true,
                false,
                0xC568A6440AC478EA,
                0xC568A6440AC478EA },
            { "bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__Mods__ReleaseNote__bnet__HttpResponseInfo_",
                &RE::RTTI::bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__Mods__ReleaseNote__bnet__HttpResponseInfo_,
                1,
                true,
                false,
                0x21C3AC82F8C5FB2A,
                0x21C3AC82F8C5FB2A },
            { "bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__Mods__SearchCuratedListsResponse__bnet__HttpResponseInfo_",
                &RE::RTTI::bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__Mods__SearchCuratedListsResponse__bnet__HttpResponseInfo_,
                1,
                true,
                false,
                0x278E5C91DE278E77,
                0x278E5C91DE278E77 },
            { "bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__Wallet__PurchasePreviewResult__bnet__HttpResponseInfo_",
                &RE::RTTI::bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__Wallet__PurchasePreviewResult__bnet__HttpResponseInfo_,
                1,
                true,
                false,
                0xA1A214439B5D3EC5,
                0xA1A214439B5D3EC5 },
            { "bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__impl__FixedVector_bnet__Legal__DocumentResult_5_1_1_bnet__impl__StdAllocator_bnet__Legal__DocumentResult____bnet_"
              "_Legal__AcceptDocumentsStatus_",
                &RE::RTTI::
                    bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__impl__FixedVector_bnet__Legal__DocumentResult_5_1_1_bnet__impl__StdAllocator_bnet__Legal__DocumentResult____bnet__Legal__AcceptDocumentsStatus_,
                1,
                true,
                false,
                0x322DD3311DF8DD42,
                0x322DD3311DF8DD42 },
            { "bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__impl__FixedVector_bnet__Legal__Document_5_1_1_bnet__impl__StdAllocator_bnet__Legal__Document____bnet__"
              "HttpResponseInfo_",
                &RE::RTTI::
                    bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__impl__FixedVector_bnet__Legal__Document_5_1_1_bnet__impl__StdAllocator_bnet__Legal__Document____bnet__HttpResponseInfo_,
                1,
                true,
                false,
                0x64C383011BD3C8C4,
                0x64C383011BD3C8C4 },
            { "bnet__detail__CallbackImpl_1_bnet__impl__FixedString_2048_1_1_bnet__impl__StdAllocator_char___bnet__HttpResponseInfo_",
                &RE::RTTI::bnet__detail__CallbackImpl_1_bnet__impl__FixedString_2048_1_1_bnet__impl__StdAllocator_char___bnet__HttpResponseInfo_,
                1,
                true,
                false,
                0x4A7CB911B9877E93,
                0x4A7CB911B9877E93 },
            { "bnet__detail__CallbackImpl_1_std__shared_ptr_bnet__ChunkUploadedResult__bnet__HttpResponseInfo_",
                &RE::RTTI::bnet__detail__CallbackImpl_1_std__shared_ptr_bnet__ChunkUploadedResult__bnet__HttpResponseInfo_,
                1,
                true,
                false,
                0x4C1B0FADC62F7316,
                0x4C1B0FADC62F7316 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__Mods__VerifiedCreatorCheckResponse_bnet__HttpResponseInfo_____"
              "CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__Mods__VerifiedCreatorCheckResponse_bnet__"
              "HttpResponseInfo_____ICopyableCallable__lambda_b7438afc9891b435608fdff844ca8d0f__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__Mods__VerifiedCreatorCheckResponse_bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__Mods__VerifiedCreatorCheckResponse_bnet__HttpResponseInfo_____ICopyableCallable__lambda_b7438afc9891b435608fdff844ca8d0f__,
                1,
                true,
                false,
                0x332F43B519709B1A,
                0x332F43B519709B1A },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__Mods__VerifiedCreatorCheckResponse_bnet__HttpResponseInfo_____"
              "CopyableCallable__lambda_b7438afc9891b435608fdff844ca8d0f__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__Mods__VerifiedCreatorCheckResponse_bnet__HttpResponseInfo_____CopyableCallable__lambda_b7438afc9891b435608fdff844ca8d0f__,
                1,
                true,
                false,
                0x30BD67433FD6979B,
                0x30BD67433FD6979B },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__Mods__VerifiedCreatorCheckResponse_bnet__HttpResponseInfo_____"
              "ICallableBase",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__Mods__VerifiedCreatorCheckResponse_bnet__HttpResponseInfo_____ICallableBase,
                1,
                true,
                false,
                0x0B5F45BFF9E53722,
                0x0B5F45BFF9E53722 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__Mods__VerifiedCreatorCheckResponse_bnet__HttpResponseInfo_____"
              "ICopyableCallable",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__Mods__VerifiedCreatorCheckResponse_bnet__HttpResponseInfo_____ICopyableCallable,
                1,
                true,
                false,
                0x1ECA4AA76E770BD6,
                0x1ECA4AA76E770BD6 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__Telemetry__EventResponse_bnet__HttpResponseInfo_____CallableBase_"
              "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__Telemetry__EventResponse_bnet__HttpResponseInfo_____"
              "ICopyableCallable__lambda_0dc2ff89bd48c41169ed35a2de49fa79__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__Telemetry__EventResponse_bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__Telemetry__EventResponse_bnet__HttpResponseInfo_____ICopyableCallable__lambda_0dc2ff89bd48c41169ed35a2de49fa79__,
                1,
                true,
                false,
                0x3F4E4A0B27C0C7BC,
                0x3F4E4A0B27C0C7BC },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__Telemetry__EventResponse_bnet__HttpResponseInfo_____"
              "CopyableCallable__lambda_0dc2ff89bd48c41169ed35a2de49fa79__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__Telemetry__EventResponse_bnet__HttpResponseInfo_____CopyableCallable__lambda_0dc2ff89bd48c41169ed35a2de49fa79__,
                1,
                true,
                false,
                0x01CFEB7A3F0CBB05,
                0x01CFEB7A3F0CBB05 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__Telemetry__EventResponse_bnet__HttpResponseInfo_____ICallableBase",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__Telemetry__EventResponse_bnet__HttpResponseInfo_____ICallableBase,
                1,
                true,
                false,
                0xCD3846B67CB9F21A,
                0xCD3846B67CB9F21A },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__Telemetry__EventResponse_bnet__HttpResponseInfo_____"
              "ICopyableCallable",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__Telemetry__EventResponse_bnet__HttpResponseInfo_____ICopyableCallable,
                1,
                true,
                false,
                0x00FA40223002DD7E,
                0x00FA40223002DD7E },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__"
              "AuthenticationStatus_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__"
              "AuthResult__bnet__Account__AuthenticationStatus_____ICopyableCallable__lambda_2c5748c935754bdb9b69cf8d6cec8b19__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__AuthenticationStatus_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__AuthenticationStatus_____ICopyableCallable__lambda_2c5748c935754bdb9b69cf8d6cec8b19__,
                1,
                true,
                false,
                0x6AB011463D5426D4,
                0x6AB011463D5426D4 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__"
              "AuthenticationStatus_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__"
              "AuthResult__bnet__Account__AuthenticationStatus_____ICopyableCallable__lambda_99cd8ed2a5931c49fdda6baa06069463__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__AuthenticationStatus_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__AuthenticationStatus_____ICopyableCallable__lambda_99cd8ed2a5931c49fdda6baa06069463__,
                1,
                true,
                false,
                0xFC2E946842733665,
                0xFC2E946842733665 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__"
              "AuthenticationStatus_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__"
              "AuthResult__bnet__Account__AuthenticationStatus_____ICopyableCallable__lambda_a0cf8dad50b551c7665f8c6f33b31101__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__AuthenticationStatus_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__AuthenticationStatus_____ICopyableCallable__lambda_a0cf8dad50b551c7665f8c6f33b31101__,
                1,
                true,
                false,
                0xB1B2225DDA1409FC,
                0xB1B2225DDA1409FC },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__"
              "AuthenticationStatus_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__"
              "AuthResult__bnet__Account__AuthenticationStatus_____ICopyableCallable__lambda_bbab24e549c70d90efeeb8a435ca630b__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__AuthenticationStatus_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__AuthenticationStatus_____ICopyableCallable__lambda_bbab24e549c70d90efeeb8a435ca630b__,
                1,
                true,
                false,
                0x5AACDD72F9665E11,
                0x5AACDD72F9665E11 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__"
              "AuthenticationStatus_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__"
              "AuthResult__bnet__Account__AuthenticationStatus_____ICopyableCallable__lambda_bf57de08030461cabecb2835eacd9fa0__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__AuthenticationStatus_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__AuthenticationStatus_____ICopyableCallable__lambda_bf57de08030461cabecb2835eacd9fa0__,
                1,
                true,
                false,
                0x34646374C3AE0C53,
                0x34646374C3AE0C53 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__"
              "AuthenticationStatus_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__"
              "AuthResult__bnet__Account__AuthenticationStatus_____ICopyableCallable__lambda_ca68e6a4c2b7b73c91fea0ba7d9b5bc6__",
                &RE::
                    RTTI::
                        bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__AuthenticationStatus_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__AuthenticationStatus_____ICopyableCallable__lambda_ca68e6a4c2b7b73c91fea0ba7d9b5bc6__,
                1,
                true,
                false,
                0xB9270D2ABD06A53F,
                0xB9270D2ABD06A53F },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__"
              "AuthenticationStatus_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__"
              "AuthResult__bnet__Account__AuthenticationStatus_____ICopyableCallable__lambda_e0bfa2c8927732c4e281d2649add3849__",
                &RE::
                    RTTI::
                        bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__AuthenticationStatus_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__AuthenticationStatus_____ICopyableCallable__lambda_e0bfa2c8927732c4e281d2649add3849__,
                1,
                true,
                false,
                0x30828E0FDA72FA55,
                0x30828E0FDA72FA55 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__"
              "AuthenticationStatus_____CopyableCallable__lambda_2c5748c935754bdb9b69cf8d6cec8b19__",
                &RE::
                    RTTI::
                        bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__AuthenticationStatus_____CopyableCallable__lambda_2c5748c935754bdb9b69cf8d6cec8b19__,
                1,
                true,
                false,
                0xE93C4524DB0C2D67,
                0xE93C4524DB0C2D67 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__"
              "AuthenticationStatus_____CopyableCallable__lambda_99cd8ed2a5931c49fdda6baa06069463__",
                &RE::
                    RTTI::
                        bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__AuthenticationStatus_____CopyableCallable__lambda_99cd8ed2a5931c49fdda6baa06069463__,
                1,
                true,
                false,
                0x24D9A8EDC1621902,
                0x24D9A8EDC1621902 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__"
              "AuthenticationStatus_____CopyableCallable__lambda_a0cf8dad50b551c7665f8c6f33b31101__",
                &RE::
                    RTTI::
                        bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__AuthenticationStatus_____CopyableCallable__lambda_a0cf8dad50b551c7665f8c6f33b31101__,
                1,
                true,
                false,
                0x8290AC0D3D8B7987,
                0x8290AC0D3D8B7987 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__"
              "AuthenticationStatus_____CopyableCallable__lambda_bbab24e549c70d90efeeb8a435ca630b__",
                &RE::
                    RTTI::
                        bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__AuthenticationStatus_____CopyableCallable__lambda_bbab24e549c70d90efeeb8a435ca630b__,
                1,
                true,
                false,
                0x197F50B55E4D985A,
                0x197F50B55E4D985A },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__"
              "AuthenticationStatus_____CopyableCallable__lambda_bf57de08030461cabecb2835eacd9fa0__",
                &RE::
                    RTTI::
                        bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__AuthenticationStatus_____CopyableCallable__lambda_bf57de08030461cabecb2835eacd9fa0__,
                1,
                true,
                false,
                0x6124E59D01EE0EFC,
                0x6124E59D01EE0EFC },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__"
              "AuthenticationStatus_____CopyableCallable__lambda_ca68e6a4c2b7b73c91fea0ba7d9b5bc6__",
                &RE::
                    RTTI::
                        bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__AuthenticationStatus_____CopyableCallable__lambda_ca68e6a4c2b7b73c91fea0ba7d9b5bc6__,
                1,
                true,
                false,
                0xB3D58EB3AE0A4808,
                0xB3D58EB3AE0A4808 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__"
              "AuthenticationStatus_____CopyableCallable__lambda_e0bfa2c8927732c4e281d2649add3849__",
                &RE::
                    RTTI::
                        bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__AuthenticationStatus_____CopyableCallable__lambda_e0bfa2c8927732c4e281d2649add3849__,
                1,
                true,
                false,
                0xBE345E4FAD823746,
                0xBE345E4FAD823746 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__"
              "AuthenticationStatus_____ICallableBase",
                &RE::
                    RTTI::
                        bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__AuthenticationStatus_____ICallableBase,
                1,
                true,
                false,
                0x80E7E6BBC87AEB7E,
                0x80E7E6BBC87AEB7E },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__"
              "AuthenticationStatus_____ICopyableCallable",
                &RE::
                    RTTI::
                        bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__AuthenticationStatus_____ICopyableCallable,
                1,
                true,
                false,
                0xC845C5CCFDC90EA2,
                0xC845C5CCFDC90EA2 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__ExternalAccountInfoResult__bnet__"
              "HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__"
              "ExternalAccountInfoResult__bnet__HttpResponseInfo_____ICopyableCallable__lambda_c2dd550c3b1908dd6607d96f060fdc04__",
                &RE::
                    RTTI::
                        bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__ExternalAccountInfoResult__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__ExternalAccountInfoResult__bnet__HttpResponseInfo_____ICopyableCallable__lambda_c2dd550c3b1908dd6607d96f060fdc04__,
                1,
                true,
                false,
                0xC24291EB49B4BD4D,
                0xC24291EB49B4BD4D },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__ExternalAccountInfoResult__bnet__"
              "HttpResponseInfo_____CopyableCallable__lambda_c2dd550c3b1908dd6607d96f060fdc04__",
                &RE::
                    RTTI::
                        bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__ExternalAccountInfoResult__bnet__HttpResponseInfo_____CopyableCallable__lambda_c2dd550c3b1908dd6607d96f060fdc04__,
                1,
                true,
                false,
                0xF03EEB4EED43C7EA,
                0xF03EEB4EED43C7EA },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__ExternalAccountInfoResult__bnet__"
              "HttpResponseInfo_____ICallableBase",
                &RE::
                    RTTI::
                        bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__ExternalAccountInfoResult__bnet__HttpResponseInfo_____ICallableBase,
                1,
                true,
                false,
                0x96E3E4DF4B991F48,
                0x96E3E4DF4B991F48 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__ExternalAccountInfoResult__bnet__"
              "HttpResponseInfo_____ICopyableCallable",
                &RE::
                    RTTI::
                        bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__ExternalAccountInfoResult__bnet__HttpResponseInfo_____ICopyableCallable,
                1,
                true,
                false,
                0xB49BE3030A652324,
                0xB49BE3030A652324 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__LinkingResult__bnet__HttpResponseInfo____"
              "_CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__LinkingResult__bnet__"
              "HttpResponseInfo_____ICopyableCallable__lambda_ebc9de367fd9436c006efd750a462274__",
                &RE::
                    RTTI::
                        bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__LinkingResult__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__LinkingResult__bnet__HttpResponseInfo_____ICopyableCallable__lambda_ebc9de367fd9436c006efd750a462274__,
                1,
                true,
                false,
                0x1E1DD2A12A21BC17,
                0x1E1DD2A12A21BC17 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__LinkingResult__bnet__HttpResponseInfo____"
              "_CopyableCallable__lambda_ebc9de367fd9436c006efd750a462274__",
                &RE::
                    RTTI::
                        bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__LinkingResult__bnet__HttpResponseInfo_____CopyableCallable__lambda_ebc9de367fd9436c006efd750a462274__,
                1,
                true,
                false,
                0xEA3943AB89F74126,
                0xEA3943AB89F74126 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__LinkingResult__bnet__HttpResponseInfo____"
              "_ICallableBase",
                &RE::
                    RTTI::
                        bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__LinkingResult__bnet__HttpResponseInfo_____ICallableBase,
                1,
                true,
                false,
                0x0A181114EDB325B2,
                0x0A181114EDB325B2 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__LinkingResult__bnet__HttpResponseInfo____"
              "_ICopyableCallable",
                &RE::
                    RTTI::
                        bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__LinkingResult__bnet__HttpResponseInfo_____ICopyableCallable,
                1,
                true,
                false,
                0xE53AA6E43CF1980E,
                0xE53AA6E43CF1980E },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__MOTD__Messages__bnet__HttpResponseInfo_____"
              "CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__MOTD__Messages__bnet__"
              "HttpResponseInfo_____ICopyableCallable__lambda_e01867cef1205c00e8c7edadaf518255__",
                &RE::
                    RTTI::
                        bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__MOTD__Messages__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__MOTD__Messages__bnet__HttpResponseInfo_____ICopyableCallable__lambda_e01867cef1205c00e8c7edadaf518255__,
                1,
                true,
                false,
                0xBBDE786E5E1BB4D1,
                0xBBDE786E5E1BB4D1 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__MOTD__Messages__bnet__HttpResponseInfo_____"
              "CopyableCallable__lambda_e01867cef1205c00e8c7edadaf518255__",
                &RE::
                    RTTI::
                        bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__MOTD__Messages__bnet__HttpResponseInfo_____CopyableCallable__lambda_e01867cef1205c00e8c7edadaf518255__,
                1,
                true,
                false,
                0x607A9B3148D701EE,
                0x607A9B3148D701EE },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__MOTD__Messages__bnet__HttpResponseInfo_____"
              "ICallableBase",
                &RE::
                    RTTI::
                        bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__MOTD__Messages__bnet__HttpResponseInfo_____ICallableBase,
                1,
                true,
                false,
                0xA878348A848AB3B4,
                0xA878348A848AB3B4 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__MOTD__Messages__bnet__HttpResponseInfo_____"
              "ICopyableCallable",
                &RE::
                    RTTI::
                        bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__MOTD__Messages__bnet__HttpResponseInfo_____ICopyableCallable,
                1,
                true,
                false,
                0x1DA179EE345484D0,
                0x1DA179EE345484D0 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Bundle__bnet__HttpResponseInfo_____"
              "CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Bundle__bnet__HttpResponseInfo_"
              "____ICopyableCallable__lambda_d8d7aa5ad5983741e244fe5362712ecd__",
                &RE::RTTI::bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Bundle__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Bundle__bnet__HttpResponseInfo_____ICopyableCallable__lambda_d8d7aa5ad5983741e244fe5362712ecd__,
                1,
                true,
                false,
                0xB65DC52D0FD4557B,
                0xB65DC52D0FD4557B },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Bundle__bnet__HttpResponseInfo_____"
              "CopyableCallable__lambda_d8d7aa5ad5983741e244fe5362712ecd__",
                &RE::
                    RTTI::
                        bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Bundle__bnet__HttpResponseInfo_____CopyableCallable__lambda_d8d7aa5ad5983741e244fe5362712ecd__,
                1,
                true,
                false,
                0x94A735A0DFDD8299,
                0x94A735A0DFDD8299 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Bundle__bnet__HttpResponseInfo_____"
              "ICallableBase",
                &RE::
                    RTTI::
                        bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Bundle__bnet__HttpResponseInfo_____ICallableBase,
                1,
                true,
                false,
                0x7E38ABA2574D704B,
                0x7E38ABA2574D704B },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Bundle__bnet__HttpResponseInfo_____"
              "ICopyableCallable",
                &RE::
                    RTTI::
                        bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Bundle__bnet__HttpResponseInfo_____ICopyableCallable,
                1,
                true,
                false,
                0xE3F1A1D74DA85907,
                0xE3F1A1D74DA85907 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Collection__bnet__HttpResponseInfo_____"
              "CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Collection__bnet__"
              "HttpResponseInfo_____ICopyableCallable__lambda_49fbb219d9af7b4f36dd014c32901436__",
                &RE::
                    RTTI::
                        bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Collection__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Collection__bnet__HttpResponseInfo_____ICopyableCallable__lambda_49fbb219d9af7b4f36dd014c32901436__,
                1,
                true,
                false,
                0xFA8D6E8B08A1B8F4,
                0xFA8D6E8B08A1B8F4 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Collection__bnet__HttpResponseInfo_____"
              "CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Collection__bnet__"
              "HttpResponseInfo_____ICopyableCallable__lambda_5e73326145ba244a2320511712107396__",
                &RE::
                    RTTI::
                        bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Collection__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Collection__bnet__HttpResponseInfo_____ICopyableCallable__lambda_5e73326145ba244a2320511712107396__,
                1,
                true,
                false,
                0x1FD3913C1AB5FB5E,
                0x1FD3913C1AB5FB5E },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Collection__bnet__HttpResponseInfo_____"
              "CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Collection__bnet__"
              "HttpResponseInfo_____ICopyableCallable__lambda_9a315ca27cd8bf429b1feb16fd219afa__",
                &RE::
                    RTTI::
                        bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Collection__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Collection__bnet__HttpResponseInfo_____ICopyableCallable__lambda_9a315ca27cd8bf429b1feb16fd219afa__,
                1,
                true,
                false,
                0x541F831C7B83CF38,
                0x541F831C7B83CF38 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Collection__bnet__HttpResponseInfo_____"
              "CopyableCallable__lambda_49fbb219d9af7b4f36dd014c32901436__",
                &RE::
                    RTTI::
                        bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Collection__bnet__HttpResponseInfo_____CopyableCallable__lambda_49fbb219d9af7b4f36dd014c32901436__,
                1,
                true,
                false,
                0x1DF237DCACA7D01E,
                0x1DF237DCACA7D01E },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Collection__bnet__HttpResponseInfo_____"
              "CopyableCallable__lambda_5e73326145ba244a2320511712107396__",
                &RE::
                    RTTI::
                        bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Collection__bnet__HttpResponseInfo_____CopyableCallable__lambda_5e73326145ba244a2320511712107396__,
                1,
                true,
                false,
                0xD64FAA73A67F0178,
                0xD64FAA73A67F0178 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Collection__bnet__HttpResponseInfo_____"
              "CopyableCallable__lambda_9a315ca27cd8bf429b1feb16fd219afa__",
                &RE::
                    RTTI::
                        bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Collection__bnet__HttpResponseInfo_____CopyableCallable__lambda_9a315ca27cd8bf429b1feb16fd219afa__,
                1,
                true,
                false,
                0x312FE811D0AF50A2,
                0x312FE811D0AF50A2 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Collection__bnet__HttpResponseInfo_____"
              "ICallableBase",
                &RE::
                    RTTI::
                        bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Collection__bnet__HttpResponseInfo_____ICallableBase,
                1,
                true,
                false,
                0xBE684E67C18348C3,
                0xBE684E67C18348C3 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Collection__bnet__HttpResponseInfo_____"
              "ICopyableCallable",
                &RE::
                    RTTI::
                        bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Collection__bnet__HttpResponseInfo_____ICopyableCallable,
                1,
                true,
                false,
                0x62B75D2B0D397FDF,
                0x62B75D2B0D397FDF },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Content__bnet__HttpResponseInfo_____"
              "CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Content__bnet__"
              "HttpResponseInfo_____ICopyableCallable__lambda_19844420caa9a8145aec57e4c89aa2b4__",
                &RE::
                    RTTI::
                        bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Content__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Content__bnet__HttpResponseInfo_____ICopyableCallable__lambda_19844420caa9a8145aec57e4c89aa2b4__,
                1,
                true,
                false,
                0x7EDD911B898A823A,
                0x7EDD911B898A823A },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Content__bnet__HttpResponseInfo_____"
              "CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Content__bnet__"
              "HttpResponseInfo_____ICopyableCallable__lambda_280ded9727a1e26e5a87f1228a879209__",
                &RE::
                    RTTI::
                        bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Content__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Content__bnet__HttpResponseInfo_____ICopyableCallable__lambda_280ded9727a1e26e5a87f1228a879209__,
                1,
                true,
                false,
                0x3E87BDBE58985D49,
                0x3E87BDBE58985D49 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Content__bnet__HttpResponseInfo_____"
              "CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Content__bnet__"
              "HttpResponseInfo_____ICopyableCallable__lambda_3cb0228eaac2ad1f4e92a8e48c5a3976__",
                &RE::
                    RTTI::
                        bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Content__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Content__bnet__HttpResponseInfo_____ICopyableCallable__lambda_3cb0228eaac2ad1f4e92a8e48c5a3976__,
                1,
                true,
                false,
                0xCFAFCA3602A3C0F9,
                0xCFAFCA3602A3C0F9 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Content__bnet__HttpResponseInfo_____"
              "CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Content__bnet__"
              "HttpResponseInfo_____ICopyableCallable__lambda_ba75da216330e677d7d9aaf12f4e48d7__",
                &RE::RTTI::bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Content__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Content__bnet__HttpResponseInfo_____ICopyableCallable__lambda_ba75da216330e677d7d9aaf12f4e48d7__,
                1,
                true,
                false,
                0x5C4FA0F6B094ECA2,
                0x5C4FA0F6B094ECA2 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Content__bnet__HttpResponseInfo_____"
              "CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Content__bnet__"
              "HttpResponseInfo_____ICopyableCallable__lambda_e2ea9900c811b1fc6dfbeda8b3a0dd5f__",
                &RE::
                    RTTI::
                        bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Content__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Content__bnet__HttpResponseInfo_____ICopyableCallable__lambda_e2ea9900c811b1fc6dfbeda8b3a0dd5f__,
                1,
                true,
                false,
                0xDFA23D3BE2A8F288,
                0xDFA23D3BE2A8F288 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Content__bnet__HttpResponseInfo_____"
              "CopyableCallable__lambda_19844420caa9a8145aec57e4c89aa2b4__",
                &RE::
                    RTTI::
                        bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Content__bnet__HttpResponseInfo_____CopyableCallable__lambda_19844420caa9a8145aec57e4c89aa2b4__,
                1,
                true,
                false,
                0x9CEDA8C63D3B2889,
                0x9CEDA8C63D3B2889 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Content__bnet__HttpResponseInfo_____"
              "CopyableCallable__lambda_280ded9727a1e26e5a87f1228a879209__",
                &RE::
                    RTTI::
                        bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Content__bnet__HttpResponseInfo_____CopyableCallable__lambda_280ded9727a1e26e5a87f1228a879209__,
                1,
                true,
                false,
                0x5AE3FF02BAFD33C6,
                0x5AE3FF02BAFD33C6 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Content__bnet__HttpResponseInfo_____"
              "CopyableCallable__lambda_3cb0228eaac2ad1f4e92a8e48c5a3976__",
                &RE::
                    RTTI::
                        bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Content__bnet__HttpResponseInfo_____CopyableCallable__lambda_3cb0228eaac2ad1f4e92a8e48c5a3976__,
                1,
                true,
                false,
                0x4E4741134DCB81BA,
                0x4E4741134DCB81BA },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Content__bnet__HttpResponseInfo_____"
              "CopyableCallable__lambda_ba75da216330e677d7d9aaf12f4e48d7__",
                &RE::
                    RTTI::
                        bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Content__bnet__HttpResponseInfo_____CopyableCallable__lambda_ba75da216330e677d7d9aaf12f4e48d7__,
                1,
                true,
                false,
                0x7B19E2EE525E31A1,
                0x7B19E2EE525E31A1 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Content__bnet__HttpResponseInfo_____"
              "CopyableCallable__lambda_e2ea9900c811b1fc6dfbeda8b3a0dd5f__",
                &RE::
                    RTTI::
                        bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Content__bnet__HttpResponseInfo_____CopyableCallable__lambda_e2ea9900c811b1fc6dfbeda8b3a0dd5f__,
                1,
                true,
                false,
                0x4244A94449A5FA33,
                0x4244A94449A5FA33 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Content__bnet__HttpResponseInfo_____"
              "ICallableBase",
                &RE::
                    RTTI::
                        bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Content__bnet__HttpResponseInfo_____ICallableBase,
                1,
                true,
                false,
                0xCCDDBDD4FC3DD062,
                0xCCDDBDD4FC3DD062 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Content__bnet__HttpResponseInfo_____"
              "ICopyableCallable",
                &RE::
                    RTTI::
                        bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Content__bnet__HttpResponseInfo_____ICopyableCallable,
                1,
                true,
                false,
                0xFD80705637ACCA9E,
                0xFD80705637ACCA9E },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__GetCuratedListResponse__bnet__"
              "HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__"
              "GetCuratedListResponse__bnet__HttpResponseInfo_____ICopyableCallable__lambda_7b2ae8c3b996c550abe404ad0e5b1e47__",
                &RE::
                    RTTI::
                        bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__GetCuratedListResponse__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__GetCuratedListResponse__bnet__HttpResponseInfo_____ICopyableCallable__lambda_7b2ae8c3b996c550abe404ad0e5b1e47__,
                1,
                true,
                false,
                0x38F3DBAB0CFAB8F7,
                0x38F3DBAB0CFAB8F7 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__GetCuratedListResponse__bnet__"
              "HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__"
              "GetCuratedListResponse__bnet__HttpResponseInfo_____ICopyableCallable__lambda_f441b7a089aaaea6276058c22baa6c41__",
                &RE::
                    RTTI::
                        bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__GetCuratedListResponse__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__GetCuratedListResponse__bnet__HttpResponseInfo_____ICopyableCallable__lambda_f441b7a089aaaea6276058c22baa6c41__,
                1,
                true,
                false,
                0x5A758E2435EE8D93,
                0x5A758E2435EE8D93 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__GetCuratedListResponse__bnet__"
              "HttpResponseInfo_____CopyableCallable__lambda_7b2ae8c3b996c550abe404ad0e5b1e47__",
                &RE::
                    RTTI::
                        bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__GetCuratedListResponse__bnet__HttpResponseInfo_____CopyableCallable__lambda_7b2ae8c3b996c550abe404ad0e5b1e47__,
                1,
                true,
                false,
                0xEFC501D9F7E57CAE,
                0xEFC501D9F7E57CAE },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__GetCuratedListResponse__bnet__"
              "HttpResponseInfo_____CopyableCallable__lambda_f441b7a089aaaea6276058c22baa6c41__",
                &RE::
                    RTTI::
                        bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__GetCuratedListResponse__bnet__HttpResponseInfo_____CopyableCallable__lambda_f441b7a089aaaea6276058c22baa6c41__,
                1,
                true,
                false,
                0xABAEA7519AC94C5A,
                0xABAEA7519AC94C5A },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__GetCuratedListResponse__bnet__"
              "HttpResponseInfo_____ICallableBase",
                &RE::
                    RTTI::
                        bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__GetCuratedListResponse__bnet__HttpResponseInfo_____ICallableBase,
                1,
                true,
                false,
                0x5FA4D0B905B8039E,
                0x5FA4D0B905B8039E },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__GetCuratedListResponse__bnet__"
              "HttpResponseInfo_____ICopyableCallable",
                &RE::
                    RTTI::
                        bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__GetCuratedListResponse__bnet__HttpResponseInfo_____ICopyableCallable,
                1,
                true,
                false,
                0xD8DE149308D7D53A,
                0xD8DE149308D7D53A },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListBundlesResponse__bnet__HttpResponseInfo_"
              "____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListBundlesResponse__bnet__"
              "HttpResponseInfo_____ICopyableCallable__lambda_0a19a9583547489a643c1d25b09011dc__",
                &RE::
                    RTTI::
                        bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListBundlesResponse__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListBundlesResponse__bnet__HttpResponseInfo_____ICopyableCallable__lambda_0a19a9583547489a643c1d25b09011dc__,
                1,
                true,
                false,
                0x48D1D5D1EB74A2A6,
                0x48D1D5D1EB74A2A6 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListBundlesResponse__bnet__HttpResponseInfo_"
              "____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListBundlesResponse__bnet__"
              "HttpResponseInfo_____ICopyableCallable__lambda_5416373e6c39c85026918ac685600025__",
                &RE::
                    RTTI::
                        bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListBundlesResponse__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListBundlesResponse__bnet__HttpResponseInfo_____ICopyableCallable__lambda_5416373e6c39c85026918ac685600025__,
                1,
                true,
                false,
                0x886E6FCF97DD8ED2,
                0x886E6FCF97DD8ED2 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListBundlesResponse__bnet__HttpResponseInfo_"
              "____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListBundlesResponse__bnet__"
              "HttpResponseInfo_____ICopyableCallable__lambda_eb78b71c8d6cc9908f9dee665c73db75__",
                &RE::
                    RTTI::
                        bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListBundlesResponse__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListBundlesResponse__bnet__HttpResponseInfo_____ICopyableCallable__lambda_eb78b71c8d6cc9908f9dee665c73db75__,
                1,
                true,
                false,
                0x44A529F2B3683FA9,
                0x44A529F2B3683FA9 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListBundlesResponse__bnet__HttpResponseInfo_"
              "____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListBundlesResponse__bnet__"
              "HttpResponseInfo_____ICopyableCallable__lambda_f5038a3a46b07fd433adb1813db79985__",
                &RE::RTTI::bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListBundlesResponse__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListBundlesResponse__bnet__HttpResponseInfo_____ICopyableCallable__lambda_f5038a3a46b07fd433adb1813db79985__,
                1,
                true,
                false,
                0x01748A416F066ECB,
                0x01748A416F066ECB },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListBundlesResponse__bnet__HttpResponseInfo_"
              "____CopyableCallable__lambda_0a19a9583547489a643c1d25b09011dc__",
                &RE::
                    RTTI::
                        bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListBundlesResponse__bnet__HttpResponseInfo_____CopyableCallable__lambda_0a19a9583547489a643c1d25b09011dc__,
                1,
                true,
                false,
                0x58CEC3129CD9081A,
                0x58CEC3129CD9081A },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListBundlesResponse__bnet__HttpResponseInfo_"
              "____CopyableCallable__lambda_5416373e6c39c85026918ac685600025__",
                &RE::
                    RTTI::
                        bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListBundlesResponse__bnet__HttpResponseInfo_____CopyableCallable__lambda_5416373e6c39c85026918ac685600025__,
                1,
                true,
                false,
                0xB8754EEE371487B6,
                0xB8754EEE371487B6 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListBundlesResponse__bnet__HttpResponseInfo_"
              "____CopyableCallable__lambda_eb78b71c8d6cc9908f9dee665c73db75__",
                &RE::
                    RTTI::
                        bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListBundlesResponse__bnet__HttpResponseInfo_____CopyableCallable__lambda_eb78b71c8d6cc9908f9dee665c73db75__,
                1,
                true,
                false,
                0xF72A8D6820BAD20D,
                0xF72A8D6820BAD20D },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListBundlesResponse__bnet__HttpResponseInfo_"
              "____CopyableCallable__lambda_f5038a3a46b07fd433adb1813db79985__",
                &RE::
                    RTTI::
                        bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListBundlesResponse__bnet__HttpResponseInfo_____CopyableCallable__lambda_f5038a3a46b07fd433adb1813db79985__,
                1,
                true,
                false,
                0xE9708880C742120F,
                0xE9708880C742120F },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListBundlesResponse__bnet__HttpResponseInfo_"
              "____ICallableBase",
                &RE::
                    RTTI::
                        bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListBundlesResponse__bnet__HttpResponseInfo_____ICallableBase,
                1,
                true,
                false,
                0x8C0F991F0C6F45C1,
                0x8C0F991F0C6F45C1 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListBundlesResponse__bnet__HttpResponseInfo_"
              "____ICopyableCallable",
                &RE::
                    RTTI::
                        bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListBundlesResponse__bnet__HttpResponseInfo_____ICopyableCallable,
                1,
                true,
                false,
                0xE5292681C38F9B35,
                0xE5292681C38F9B35 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListCategoriesResponse__bnet__"
              "HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__"
              "ListCategoriesResponse__bnet__HttpResponseInfo_____ICopyableCallable__lambda_bfe8378b8aa588e20458806ccc5cafad__",
                &RE::
                    RTTI::
                        bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListCategoriesResponse__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListCategoriesResponse__bnet__HttpResponseInfo_____ICopyableCallable__lambda_bfe8378b8aa588e20458806ccc5cafad__,
                1,
                true,
                false,
                0x796196566EF920AA,
                0x796196566EF920AA },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListCategoriesResponse__bnet__"
              "HttpResponseInfo_____CopyableCallable__lambda_bfe8378b8aa588e20458806ccc5cafad__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListCategoriesResponse__bnet__HttpResponseInfo_____CopyableCallable__lambda_bfe8378b8aa588e20458806ccc5cafad__,
                1,
                true,
                false,
                0x6C27CA40CEC88259,
                0x6C27CA40CEC88259 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListCategoriesResponse__bnet__"
              "HttpResponseInfo_____ICallableBase",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListCategoriesResponse__bnet__HttpResponseInfo_____ICallableBase,
                1,
                true,
                false,
                0x30A81BF9BE86D5FC,
                0x30A81BF9BE86D5FC },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListCategoriesResponse__bnet__"
              "HttpResponseInfo_____ICopyableCallable",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListCategoriesResponse__bnet__HttpResponseInfo_____ICopyableCallable,
                1,
                true,
                false,
                0xAD779751EFB25198,
                0xAD779751EFB25198 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListCollectionResponse__bnet__"
              "HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__"
              "ListCollectionResponse__bnet__HttpResponseInfo_____ICopyableCallable__lambda_d4b5c51e81d59193dd702c093fbeb980__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListCollectionResponse__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListCollectionResponse__bnet__HttpResponseInfo_____ICopyableCallable__lambda_d4b5c51e81d59193dd702c093fbeb980__,
                1,
                true,
                false,
                0x564BBFD9544B54C0,
                0x564BBFD9544B54C0 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListCollectionResponse__bnet__"
              "HttpResponseInfo_____CopyableCallable__lambda_d4b5c51e81d59193dd702c093fbeb980__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListCollectionResponse__bnet__HttpResponseInfo_____CopyableCallable__lambda_d4b5c51e81d59193dd702c093fbeb980__,
                1,
                true,
                false,
                0xEB23B5E773339DAB,
                0xEB23B5E773339DAB },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListCollectionResponse__bnet__"
              "HttpResponseInfo_____ICallableBase",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListCollectionResponse__bnet__HttpResponseInfo_____ICallableBase,
                1,
                true,
                false,
                0x89F72D1DD7BA6084,
                0x89F72D1DD7BA6084 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListCollectionResponse__bnet__"
              "HttpResponseInfo_____ICopyableCallable",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListCollectionResponse__bnet__HttpResponseInfo_____ICopyableCallable,
                1,
                true,
                false,
                0x05079C8A8315EEB0,
                0x05079C8A8315EEB0 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_"
              "____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__"
              "HttpResponseInfo_____ICopyableCallable__lambda_0334f3ea506f392b6646d961847017d0__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____ICopyableCallable__lambda_0334f3ea506f392b6646d961847017d0__,
                1,
                true,
                false,
                0x7ABD617F33700822,
                0x7ABD617F33700822 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_"
              "____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__"
              "HttpResponseInfo_____ICopyableCallable__lambda_11e3dfc8128f97146ead8310cb7ea3c4__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____ICopyableCallable__lambda_11e3dfc8128f97146ead8310cb7ea3c4__,
                1,
                true,
                false,
                0xD764DD7865E5D5A2,
                0xD764DD7865E5D5A2 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_"
              "____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__"
              "HttpResponseInfo_____ICopyableCallable__lambda_33e087ccc33c9566228bc51523154c11__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____ICopyableCallable__lambda_33e087ccc33c9566228bc51523154c11__,
                1,
                true,
                false,
                0xB5219CBF6736B051,
                0xB5219CBF6736B051 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_"
              "____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__"
              "HttpResponseInfo_____ICopyableCallable__lambda_3fbfdc5799edac0af451d6bbf3745028__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____ICopyableCallable__lambda_3fbfdc5799edac0af451d6bbf3745028__,
                1,
                true,
                false,
                0x8C23FEBCCE0B6A6E,
                0x8C23FEBCCE0B6A6E },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_"
              "____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__"
              "HttpResponseInfo_____ICopyableCallable__lambda_488a31f8b3baba8d09d1b23060ebb378__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____ICopyableCallable__lambda_488a31f8b3baba8d09d1b23060ebb378__,
                1,
                true,
                false,
                0xA871DEFEFAAA7489,
                0xA871DEFEFAAA7489 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_"
              "____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__"
              "HttpResponseInfo_____ICopyableCallable__lambda_5db3173522e76fa2612e891053a0c249__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____ICopyableCallable__lambda_5db3173522e76fa2612e891053a0c249__,
                1,
                true,
                false,
                0x118FFAC3BC9DDB59,
                0x118FFAC3BC9DDB59 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_"
              "____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__"
              "HttpResponseInfo_____ICopyableCallable__lambda_64ddf96ef1d7d7cb8bbc5b3760eb3041__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____ICopyableCallable__lambda_64ddf96ef1d7d7cb8bbc5b3760eb3041__,
                1,
                true,
                false,
                0xF6E2A9CEA7CC1ECC,
                0xF6E2A9CEA7CC1ECC },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_"
              "____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__"
              "HttpResponseInfo_____ICopyableCallable__lambda_72ad632ec4450f84072973c713edcddd__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____ICopyableCallable__lambda_72ad632ec4450f84072973c713edcddd__,
                1,
                true,
                false,
                0x55C07B4C276A077B,
                0x55C07B4C276A077B },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_"
              "____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__"
              "HttpResponseInfo_____ICopyableCallable__lambda_821275105d9be6e9f348459d3e27846b__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____ICopyableCallable__lambda_821275105d9be6e9f348459d3e27846b__,
                1,
                true,
                false,
                0xFC1EF3776049A70E,
                0xFC1EF3776049A70E },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_"
              "____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__"
              "HttpResponseInfo_____ICopyableCallable__lambda_83c0c6d7897936d7f5f63d2879161653__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____ICopyableCallable__lambda_83c0c6d7897936d7f5f63d2879161653__,
                1,
                true,
                false,
                0xF19F0DC811FFFF22,
                0xF19F0DC811FFFF22 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_"
              "____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__"
              "HttpResponseInfo_____ICopyableCallable__lambda_a5795ecf1a4a81cb6d8e78fa65590e65__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____ICopyableCallable__lambda_a5795ecf1a4a81cb6d8e78fa65590e65__,
                1,
                true,
                false,
                0x79E70E449AFFEBA5,
                0x79E70E449AFFEBA5 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_"
              "____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__"
              "HttpResponseInfo_____ICopyableCallable__lambda_b2ba0ed3210bccf27d0153a98ed4a72d__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____ICopyableCallable__lambda_b2ba0ed3210bccf27d0153a98ed4a72d__,
                1,
                true,
                false,
                0x1359FB5D6ABC905E,
                0x1359FB5D6ABC905E },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_"
              "____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__"
              "HttpResponseInfo_____ICopyableCallable__lambda_b2bc74e0f239af68c8bfd8eb6d188245__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____ICopyableCallable__lambda_b2bc74e0f239af68c8bfd8eb6d188245__,
                1,
                true,
                false,
                0x60C52225462E0553,
                0x60C52225462E0553 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_"
              "____CopyableCallable__lambda_0334f3ea506f392b6646d961847017d0__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CopyableCallable__lambda_0334f3ea506f392b6646d961847017d0__,
                1,
                true,
                false,
                0xD580816C94708F76,
                0xD580816C94708F76 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_"
              "____CopyableCallable__lambda_11e3dfc8128f97146ead8310cb7ea3c4__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CopyableCallable__lambda_11e3dfc8128f97146ead8310cb7ea3c4__,
                1,
                true,
                false,
                0xF3CF0421C1001F96,
                0xF3CF0421C1001F96 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_"
              "____CopyableCallable__lambda_33e087ccc33c9566228bc51523154c11__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CopyableCallable__lambda_33e087ccc33c9566228bc51523154c11__,
                1,
                true,
                false,
                0xAE162B282EDD157D,
                0xAE162B282EDD157D },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_"
              "____CopyableCallable__lambda_3fbfdc5799edac0af451d6bbf3745028__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CopyableCallable__lambda_3fbfdc5799edac0af451d6bbf3745028__,
                1,
                true,
                false,
                0x9B64FAC2720E2852,
                0x9B64FAC2720E2852 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_"
              "____CopyableCallable__lambda_488a31f8b3baba8d09d1b23060ebb378__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CopyableCallable__lambda_488a31f8b3baba8d09d1b23060ebb378__,
                1,
                true,
                false,
                0xB17EB4EEA8379E05,
                0xB17EB4EEA8379E05 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_"
              "____CopyableCallable__lambda_5db3173522e76fa2612e891053a0c249__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CopyableCallable__lambda_5db3173522e76fa2612e891053a0c249__,
                1,
                true,
                false,
                0xA768D10E278F1DFD,
                0xA768D10E278F1DFD },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_"
              "____CopyableCallable__lambda_64ddf96ef1d7d7cb8bbc5b3760eb3041__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CopyableCallable__lambda_64ddf96ef1d7d7cb8bbc5b3760eb3041__,
                1,
                true,
                false,
                0x72907EAE64F04A08,
                0x72907EAE64F04A08 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_"
              "____CopyableCallable__lambda_72ad632ec4450f84072973c713edcddd__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CopyableCallable__lambda_72ad632ec4450f84072973c713edcddd__,
                1,
                true,
                false,
                0x6FA5123373B65357,
                0x6FA5123373B65357 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_"
              "____CopyableCallable__lambda_821275105d9be6e9f348459d3e27846b__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CopyableCallable__lambda_821275105d9be6e9f348459d3e27846b__,
                1,
                true,
                false,
                0x98B600DAD7649F22,
                0x98B600DAD7649F22 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_"
              "____CopyableCallable__lambda_83c0c6d7897936d7f5f63d2879161653__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CopyableCallable__lambda_83c0c6d7897936d7f5f63d2879161653__,
                1,
                true,
                false,
                0xDB57038209579566,
                0xDB57038209579566 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_"
              "____CopyableCallable__lambda_a5795ecf1a4a81cb6d8e78fa65590e65__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CopyableCallable__lambda_a5795ecf1a4a81cb6d8e78fa65590e65__,
                1,
                true,
                false,
                0xBCFEB2E503A56021,
                0xBCFEB2E503A56021 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_"
              "____CopyableCallable__lambda_b2ba0ed3210bccf27d0153a98ed4a72d__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CopyableCallable__lambda_b2ba0ed3210bccf27d0153a98ed4a72d__,
                1,
                true,
                false,
                0x2C3AD3EC5F61DCDA,
                0x2C3AD3EC5F61DCDA },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_"
              "____CopyableCallable__lambda_b2bc74e0f239af68c8bfd8eb6d188245__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CopyableCallable__lambda_b2bc74e0f239af68c8bfd8eb6d188245__,
                1,
                true,
                false,
                0x6A11727B79FF192F,
                0x6A11727B79FF192F },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_"
              "____ICallableBase",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____ICallableBase,
                1,
                true,
                false,
                0xE3AF66B5B7BB0D41,
                0xE3AF66B5B7BB0D41 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_"
              "____ICopyableCallable",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____ICopyableCallable,
                1,
                true,
                false,
                0x092F7B36C1DEA77D,
                0x092F7B36C1DEA77D },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__MultipartUploadSession__bnet__"
              "HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__"
              "MultipartUploadSession__bnet__HttpResponseInfo_____ICopyableCallable__lambda_7a31e167553e9afbc526f28bcd4a3dd6__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__MultipartUploadSession__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__MultipartUploadSession__bnet__HttpResponseInfo_____ICopyableCallable__lambda_7a31e167553e9afbc526f28bcd4a3dd6__,
                1,
                true,
                false,
                0xFCE8138A2D780755,
                0xFCE8138A2D780755 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__MultipartUploadSession__bnet__"
              "HttpResponseInfo_____CopyableCallable__lambda_7a31e167553e9afbc526f28bcd4a3dd6__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__MultipartUploadSession__bnet__HttpResponseInfo_____CopyableCallable__lambda_7a31e167553e9afbc526f28bcd4a3dd6__,
                1,
                true,
                false,
                0xD410DEC5FE64038E,
                0xD410DEC5FE64038E },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__MultipartUploadSession__bnet__"
              "HttpResponseInfo_____ICallableBase",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__MultipartUploadSession__bnet__HttpResponseInfo_____ICallableBase,
                1,
                true,
                false,
                0xF9B5B4A8DE1C0880,
                0xF9B5B4A8DE1C0880 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__MultipartUploadSession__bnet__"
              "HttpResponseInfo_____ICopyableCallable",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__MultipartUploadSession__bnet__HttpResponseInfo_____ICopyableCallable,
                1,
                true,
                false,
                0x78B43949A11D4024,
                0x78B43949A11D4024 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ReleaseNote__bnet__HttpResponseInfo_____"
              "CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ReleaseNote__bnet__"
              "HttpResponseInfo_____ICopyableCallable__lambda_011b78ece2e776a201ecd4d2f293fd79__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ReleaseNote__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ReleaseNote__bnet__HttpResponseInfo_____ICopyableCallable__lambda_011b78ece2e776a201ecd4d2f293fd79__,
                1,
                true,
                false,
                0x11E738E3B7564826,
                0x11E738E3B7564826 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ReleaseNote__bnet__HttpResponseInfo_____"
              "CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ReleaseNote__bnet__"
              "HttpResponseInfo_____ICopyableCallable__lambda_87f3477ec2164b75511a3457e032a12e__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ReleaseNote__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ReleaseNote__bnet__HttpResponseInfo_____ICopyableCallable__lambda_87f3477ec2164b75511a3457e032a12e__,
                1,
                true,
                false,
                0xF5AA3B25484C9204,
                0xF5AA3B25484C9204 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ReleaseNote__bnet__HttpResponseInfo_____"
              "CopyableCallable__lambda_011b78ece2e776a201ecd4d2f293fd79__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ReleaseNote__bnet__HttpResponseInfo_____CopyableCallable__lambda_011b78ece2e776a201ecd4d2f293fd79__,
                1,
                true,
                false,
                0xB34E1C8D4F273B31,
                0xB34E1C8D4F273B31 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ReleaseNote__bnet__HttpResponseInfo_____"
              "CopyableCallable__lambda_87f3477ec2164b75511a3457e032a12e__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ReleaseNote__bnet__HttpResponseInfo_____CopyableCallable__lambda_87f3477ec2164b75511a3457e032a12e__,
                1,
                true,
                false,
                0xB572FB9223BFBAA3,
                0xB572FB9223BFBAA3 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ReleaseNote__bnet__HttpResponseInfo_____"
              "ICallableBase",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ReleaseNote__bnet__HttpResponseInfo_____ICallableBase,
                1,
                true,
                false,
                0xCD5DE0133D227E1A,
                0xCD5DE0133D227E1A },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ReleaseNote__bnet__HttpResponseInfo_____"
              "ICopyableCallable",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ReleaseNote__bnet__HttpResponseInfo_____ICopyableCallable,
                1,
                true,
                false,
                0xADE9BC8B0FA31966,
                0xADE9BC8B0FA31966 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__SearchCuratedListsResponse__bnet__"
              "HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__"
              "SearchCuratedListsResponse__bnet__HttpResponseInfo_____ICopyableCallable__lambda_5fd8b127f17e4690dbc033cf519d6408__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__SearchCuratedListsResponse__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__SearchCuratedListsResponse__bnet__HttpResponseInfo_____ICopyableCallable__lambda_5fd8b127f17e4690dbc033cf519d6408__,
                1,
                true,
                false,
                0xF1E637177C4C39A1,
                0xF1E637177C4C39A1 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__SearchCuratedListsResponse__bnet__"
              "HttpResponseInfo_____CopyableCallable__lambda_5fd8b127f17e4690dbc033cf519d6408__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__SearchCuratedListsResponse__bnet__HttpResponseInfo_____CopyableCallable__lambda_5fd8b127f17e4690dbc033cf519d6408__,
                1,
                true,
                false,
                0xDAE1951B82979F7F,
                0xDAE1951B82979F7F },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__SearchCuratedListsResponse__bnet__"
              "HttpResponseInfo_____ICallableBase",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__SearchCuratedListsResponse__bnet__HttpResponseInfo_____ICallableBase,
                1,
                true,
                false,
                0xC6549A4EC2BA9787,
                0xC6549A4EC2BA9787 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__SearchCuratedListsResponse__bnet__"
              "HttpResponseInfo_____ICopyableCallable",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__SearchCuratedListsResponse__bnet__HttpResponseInfo_____ICopyableCallable,
                1,
                true,
                false,
                0x6DC6F8BB392E02E3,
                0x6DC6F8BB392E02E3 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__TitleStorage__DownloadData__bnet__"
              "HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__TitleStorage__"
              "DownloadData__bnet__HttpResponseInfo_____ICopyableCallable__lambda_4a833c8bf71aaedb68aece769b989460__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__TitleStorage__DownloadData__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__TitleStorage__DownloadData__bnet__HttpResponseInfo_____ICopyableCallable__lambda_4a833c8bf71aaedb68aece769b989460__,
                1,
                true,
                false,
                0xB1538BFFD33FDA4E,
                0xB1538BFFD33FDA4E },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__TitleStorage__DownloadData__bnet__"
              "HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__TitleStorage__"
              "DownloadData__bnet__HttpResponseInfo_____ICopyableCallable__lambda_79fcc4ddb51e666be605deeafa59c90a__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__TitleStorage__DownloadData__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__TitleStorage__DownloadData__bnet__HttpResponseInfo_____ICopyableCallable__lambda_79fcc4ddb51e666be605deeafa59c90a__,
                1,
                true,
                false,
                0xDFDD6C81D73BF223,
                0xDFDD6C81D73BF223 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__TitleStorage__DownloadData__bnet__"
              "HttpResponseInfo_____CopyableCallable__lambda_4a833c8bf71aaedb68aece769b989460__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__TitleStorage__DownloadData__bnet__HttpResponseInfo_____CopyableCallable__lambda_4a833c8bf71aaedb68aece769b989460__,
                1,
                true,
                false,
                0xD526203794A6F6AA,
                0xD526203794A6F6AA },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__TitleStorage__DownloadData__bnet__"
              "HttpResponseInfo_____CopyableCallable__lambda_79fcc4ddb51e666be605deeafa59c90a__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__TitleStorage__DownloadData__bnet__HttpResponseInfo_____CopyableCallable__lambda_79fcc4ddb51e666be605deeafa59c90a__,
                1,
                true,
                false,
                0x737F05D4DE6EB3AF,
                0x737F05D4DE6EB3AF },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__TitleStorage__DownloadData__bnet__"
              "HttpResponseInfo_____ICallableBase",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__TitleStorage__DownloadData__bnet__HttpResponseInfo_____ICallableBase,
                1,
                true,
                false,
                0xB9261F613C15A539,
                0xB9261F613C15A539 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__TitleStorage__DownloadData__bnet__"
              "HttpResponseInfo_____ICopyableCallable",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__TitleStorage__DownloadData__bnet__HttpResponseInfo_____ICopyableCallable,
                1,
                true,
                false,
                0xAF19304A0EC7CA1D,
                0xAF19304A0EC7CA1D },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Wallet__Balance__bnet__HttpResponseInfo_____"
              "CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Wallet__Balance__bnet__"
              "HttpResponseInfo_____ICopyableCallable__lambda_bf29759697eaf8d5eeed6d87f32bf029__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Wallet__Balance__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Wallet__Balance__bnet__HttpResponseInfo_____ICopyableCallable__lambda_bf29759697eaf8d5eeed6d87f32bf029__,
                1,
                true,
                false,
                0x7149F79A7047FCF6,
                0x470204AF09B1A7C8 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Wallet__Balance__bnet__HttpResponseInfo_____"
              "CopyableCallable__lambda_bf29759697eaf8d5eeed6d87f32bf029__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Wallet__Balance__bnet__HttpResponseInfo_____CopyableCallable__lambda_bf29759697eaf8d5eeed6d87f32bf029__,
                1,
                true,
                false,
                0x7BFC2050B8ED6790,
                0x2434371D508B4396 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Wallet__Balance__bnet__HttpResponseInfo_____"
              "ICallableBase",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Wallet__Balance__bnet__HttpResponseInfo_____ICallableBase,
                1,
                true,
                false,
                0x099EA5E113EAA9EB,
                0x099EA5E113EAA9EB },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Wallet__Balance__bnet__HttpResponseInfo_____"
              "ICopyableCallable",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Wallet__Balance__bnet__HttpResponseInfo_____ICopyableCallable,
                1,
                true,
                false,
                0xF3E12E3B787F60EF,
                0xF3E12E3B787F60EF },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Wallet__PurchasePreviewResult__bnet__"
              "HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Wallet__"
              "PurchasePreviewResult__bnet__HttpResponseInfo_____ICopyableCallable__lambda_807c29676888dab46b652176270b2966__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Wallet__PurchasePreviewResult__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Wallet__PurchasePreviewResult__bnet__HttpResponseInfo_____ICopyableCallable__lambda_807c29676888dab46b652176270b2966__,
                1,
                true,
                false,
                0x7817AC4BB32DF1B7,
                0x7817AC4BB32DF1B7 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Wallet__PurchasePreviewResult__bnet__"
              "HttpResponseInfo_____CopyableCallable__lambda_807c29676888dab46b652176270b2966__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Wallet__PurchasePreviewResult__bnet__HttpResponseInfo_____CopyableCallable__lambda_807c29676888dab46b652176270b2966__,
                1,
                true,
                false,
                0xDEB9AC66C2645E81,
                0xDEB9AC66C2645E81 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Wallet__PurchasePreviewResult__bnet__"
              "HttpResponseInfo_____ICallableBase",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Wallet__PurchasePreviewResult__bnet__HttpResponseInfo_____ICallableBase,
                1,
                true,
                false,
                0x1B415CB1ED994507,
                0x1B415CB1ED994507 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Wallet__PurchasePreviewResult__bnet__"
              "HttpResponseInfo_____ICopyableCallable",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Wallet__PurchasePreviewResult__bnet__HttpResponseInfo_____ICopyableCallable,
                1,
                true,
                false,
                0x3EAB3EB719B88573,
                0x3EAB3EB719B88573 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Wallet__PurchaseResult__bnet__HttpResponseInfo____"
              "_CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Wallet__PurchaseResult__bnet__"
              "HttpResponseInfo_____ICopyableCallable__lambda_d024ee770db9e2b7c007557f0aca2ef8__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Wallet__PurchaseResult__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Wallet__PurchaseResult__bnet__HttpResponseInfo_____ICopyableCallable__lambda_d024ee770db9e2b7c007557f0aca2ef8__,
                1,
                true,
                false,
                0x3229B399200065FB,
                0x3229B399200065FB },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Wallet__PurchaseResult__bnet__HttpResponseInfo____"
              "_CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Wallet__PurchaseResult__bnet__"
              "HttpResponseInfo_____ICopyableCallable__lambda_fce559dc0e0d343f4b4e66666cd3217e__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Wallet__PurchaseResult__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Wallet__PurchaseResult__bnet__HttpResponseInfo_____ICopyableCallable__lambda_fce559dc0e0d343f4b4e66666cd3217e__,
                1,
                true,
                false,
                0xE1F97F971A80ED50,
                0x442D5912F22F4EE6 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Wallet__PurchaseResult__bnet__HttpResponseInfo____"
              "_CopyableCallable__lambda_d024ee770db9e2b7c007557f0aca2ef8__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Wallet__PurchaseResult__bnet__HttpResponseInfo_____CopyableCallable__lambda_d024ee770db9e2b7c007557f0aca2ef8__,
                1,
                true,
                false,
                0xF37C04D713C02923,
                0xF37C04D713C02923 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Wallet__PurchaseResult__bnet__HttpResponseInfo____"
              "_CopyableCallable__lambda_fce559dc0e0d343f4b4e66666cd3217e__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Wallet__PurchaseResult__bnet__HttpResponseInfo_____CopyableCallable__lambda_fce559dc0e0d343f4b4e66666cd3217e__,
                1,
                true,
                false,
                0x997088CBB1C55CC8,
                0xF2DA17EB2A36F4DE },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Wallet__PurchaseResult__bnet__HttpResponseInfo____"
              "_ICallableBase",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Wallet__PurchaseResult__bnet__HttpResponseInfo_____ICallableBase,
                1,
                true,
                false,
                0x04CEE85EF0107C75,
                0x04CEE85EF0107C75 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Wallet__PurchaseResult__bnet__HttpResponseInfo____"
              "_ICopyableCallable",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Wallet__PurchaseResult__bnet__HttpResponseInfo_____ICopyableCallable,
                1,
                true,
                false,
                0xD45197C6E917D5C9,
                0xD45197C6E917D5C9 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__impl__FixedVector_bnet__Legal__DocumentResult_5_1_"
              "1_bnet__impl__StdAllocator_bnet__Legal__DocumentResult____bnet__Legal__AcceptDocumentsStatus_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__"
              "attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__impl__FixedVector_bnet__Legal__DocumentResult_5_1_1_bnet__impl__StdAllocator_bnet__Legal__"
              "DocumentResult____bnet__Legal__AcceptDocumentsStatus_____ICopyableCallable__lambda_e3c247c7320b6e556d66d3657c12b32a__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__impl__FixedVector_bnet__Legal__DocumentResult_5_1_1_bnet__impl__StdAllocator_bnet__Legal__DocumentResult____bnet__Legal__AcceptDocumentsStatus_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__impl__FixedVector_bnet__Legal__DocumentResult_5_1_1_bnet__impl__StdAllocator_bnet__Legal__DocumentResult____bnet__Legal__AcceptDocumentsStatus_____ICopyableCallable__lambda_e3c247c7320b6e556d66d3657c12b32a__,
                1,
                true,
                false,
                0xFE556F22EC4D3A1C,
                0xFE556F22EC4D3A1C },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__impl__FixedVector_bnet__Legal__DocumentResult_5_1_"
              "1_bnet__impl__StdAllocator_bnet__Legal__DocumentResult____bnet__Legal__AcceptDocumentsStatus_____CopyableCallable__lambda_e3c247c7320b6e556d66d3657c12b32a__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__impl__FixedVector_bnet__Legal__DocumentResult_5_1_1_bnet__impl__StdAllocator_bnet__Legal__DocumentResult____bnet__Legal__AcceptDocumentsStatus_____CopyableCallable__lambda_e3c247c7320b6e556d66d3657c12b32a__,
                1,
                true,
                false,
                0x18EBB21C45690ADB,
                0x18EBB21C45690ADB },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__impl__FixedVector_bnet__Legal__DocumentResult_5_1_"
              "1_bnet__impl__StdAllocator_bnet__Legal__DocumentResult____bnet__Legal__AcceptDocumentsStatus_____ICallableBase",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__impl__FixedVector_bnet__Legal__DocumentResult_5_1_1_bnet__impl__StdAllocator_bnet__Legal__DocumentResult____bnet__Legal__AcceptDocumentsStatus_____ICallableBase,
                1,
                true,
                false,
                0xD258F72FD8655978,
                0xD258F72FD8655978 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__impl__FixedVector_bnet__Legal__DocumentResult_5_1_"
              "1_bnet__impl__StdAllocator_bnet__Legal__DocumentResult____bnet__Legal__AcceptDocumentsStatus_____ICopyableCallable",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__impl__FixedVector_bnet__Legal__DocumentResult_5_1_1_bnet__impl__StdAllocator_bnet__Legal__DocumentResult____bnet__Legal__AcceptDocumentsStatus_____ICopyableCallable,
                1,
                true,
                false,
                0x19930584FA73A194,
                0x19930584FA73A194 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__impl__FixedVector_bnet__Legal__Document_5_1_1_"
              "bnet__impl__StdAllocator_bnet__Legal__Document____bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_"
              "bnet__CallbackParams_bnet__UniquePtr_bnet__impl__FixedVector_bnet__Legal__Document_5_1_1_bnet__impl__StdAllocator_bnet__Legal__Document____bnet__HttpResponseInfo___"
              "__ICopyableCallable__lambda_207ceef7ce8d7d2573a247f40580b845__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__impl__FixedVector_bnet__Legal__Document_5_1_1_bnet__impl__StdAllocator_bnet__Legal__Document____bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__impl__FixedVector_bnet__Legal__Document_5_1_1_bnet__impl__StdAllocator_bnet__Legal__Document____bnet__HttpResponseInfo_____ICopyableCallable__lambda_207ceef7ce8d7d2573a247f40580b845__,
                1,
                true,
                false,
                0xFD162BD59208A8BF,
                0xFD162BD59208A8BF },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__impl__FixedVector_bnet__Legal__Document_5_1_1_"
              "bnet__impl__StdAllocator_bnet__Legal__Document____bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_"
              "bnet__CallbackParams_bnet__UniquePtr_bnet__impl__FixedVector_bnet__Legal__Document_5_1_1_bnet__impl__StdAllocator_bnet__Legal__Document____bnet__HttpResponseInfo___"
              "__ICopyableCallable__lambda_ea79fcca329a4abbf6ff605b0628b773__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__impl__FixedVector_bnet__Legal__Document_5_1_1_bnet__impl__StdAllocator_bnet__Legal__Document____bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__impl__FixedVector_bnet__Legal__Document_5_1_1_bnet__impl__StdAllocator_bnet__Legal__Document____bnet__HttpResponseInfo_____ICopyableCallable__lambda_ea79fcca329a4abbf6ff605b0628b773__,
                1,
                true,
                false,
                0xBA7956B9C736BD4D,
                0xBA7956B9C736BD4D },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__impl__FixedVector_bnet__Legal__Document_5_1_1_"
              "bnet__impl__StdAllocator_bnet__Legal__Document____bnet__HttpResponseInfo_____CopyableCallable__lambda_207ceef7ce8d7d2573a247f40580b845__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__impl__FixedVector_bnet__Legal__Document_5_1_1_bnet__impl__StdAllocator_bnet__Legal__Document____bnet__HttpResponseInfo_____CopyableCallable__lambda_207ceef7ce8d7d2573a247f40580b845__,
                1,
                true,
                false,
                0x2D95BB1E8FA56359,
                0x2D95BB1E8FA56359 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__impl__FixedVector_bnet__Legal__Document_5_1_1_"
              "bnet__impl__StdAllocator_bnet__Legal__Document____bnet__HttpResponseInfo_____CopyableCallable__lambda_ea79fcca329a4abbf6ff605b0628b773__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__impl__FixedVector_bnet__Legal__Document_5_1_1_bnet__impl__StdAllocator_bnet__Legal__Document____bnet__HttpResponseInfo_____CopyableCallable__lambda_ea79fcca329a4abbf6ff605b0628b773__,
                1,
                true,
                false,
                0x47675DAA5C500153,
                0x47675DAA5C500153 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__impl__FixedVector_bnet__Legal__Document_5_1_1_"
              "bnet__impl__StdAllocator_bnet__Legal__Document____bnet__HttpResponseInfo_____ICallableBase",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__impl__FixedVector_bnet__Legal__Document_5_1_1_bnet__impl__StdAllocator_bnet__Legal__Document____bnet__HttpResponseInfo_____ICallableBase,
                1,
                true,
                false,
                0x284CF128911480A0,
                0x284CF128911480A0 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__impl__FixedVector_bnet__Legal__Document_5_1_1_"
              "bnet__impl__StdAllocator_bnet__Legal__Document____bnet__HttpResponseInfo_____ICopyableCallable",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__impl__FixedVector_bnet__Legal__Document_5_1_1_bnet__impl__StdAllocator_bnet__Legal__Document____bnet__HttpResponseInfo_____ICopyableCallable,
                1,
                true,
                false,
                0x8B91CB623B9AFF0C,
                0x8B91CB623B9AFF0C },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_std__vector_bnet__Entitlements__Item_bnet__impl__"
              "StdAllocator_bnet__Entitlements__Item____bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__"
              "CallbackParams_bnet__UniquePtr_std__vector_bnet__Entitlements__Item_bnet__impl__StdAllocator_bnet__Entitlements__Item____bnet__HttpResponseInfo_____"
              "ICopyableCallable__lambda_34c2de899831ef32a3ce3adf126c34d5__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_std__vector_bnet__Entitlements__Item_bnet__impl__StdAllocator_bnet__Entitlements__Item____bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_std__vector_bnet__Entitlements__Item_bnet__impl__StdAllocator_bnet__Entitlements__Item____bnet__HttpResponseInfo_____ICopyableCallable__lambda_34c2de899831ef32a3ce3adf126c34d5__,
                1,
                true,
                false,
                0xF9BCAC46AF1090FA,
                0xF9BCAC46AF1090FA },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_std__vector_bnet__Entitlements__Item_bnet__impl__"
              "StdAllocator_bnet__Entitlements__Item____bnet__HttpResponseInfo_____CopyableCallable__lambda_34c2de899831ef32a3ce3adf126c34d5__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_std__vector_bnet__Entitlements__Item_bnet__impl__StdAllocator_bnet__Entitlements__Item____bnet__HttpResponseInfo_____CopyableCallable__lambda_34c2de899831ef32a3ce3adf126c34d5__,
                1,
                true,
                false,
                0x10ACE9D3E7735727,
                0x10ACE9D3E7735727 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_std__vector_bnet__Entitlements__Item_bnet__impl__"
              "StdAllocator_bnet__Entitlements__Item____bnet__HttpResponseInfo_____ICallableBase",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_std__vector_bnet__Entitlements__Item_bnet__impl__StdAllocator_bnet__Entitlements__Item____bnet__HttpResponseInfo_____ICallableBase,
                1,
                true,
                false,
                0x978D61C842E75226,
                0x978D61C842E75226 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_std__vector_bnet__Entitlements__Item_bnet__impl__"
              "StdAllocator_bnet__Entitlements__Item____bnet__HttpResponseInfo_____ICopyableCallable",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_std__vector_bnet__Entitlements__Item_bnet__impl__StdAllocator_bnet__Entitlements__Item____bnet__HttpResponseInfo_____ICopyableCallable,
                1,
                true,
                false,
                0xD8B75A86E16BC612,
                0xD8B75A86E16BC612 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__impl__FixedString_2048_1_1_bnet__impl__StdAllocator_char___bnet__"
              "HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__impl__FixedString_2048_1_1_bnet_"
              "_impl__StdAllocator_char___bnet__HttpResponseInfo_____ICopyableCallable__lambda_850352f01067750e1a63258a75e3e52a__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__impl__FixedString_2048_1_1_bnet__impl__StdAllocator_char___bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__impl__FixedString_2048_1_1_bnet__impl__StdAllocator_char___bnet__HttpResponseInfo_____ICopyableCallable__lambda_850352f01067750e1a63258a75e3e52a__,
                1,
                true,
                false,
                0x752DB1D7DD364827,
                0x752DB1D7DD364827 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__impl__FixedString_2048_1_1_bnet__impl__StdAllocator_char___bnet__"
              "HttpResponseInfo_____CopyableCallable__lambda_850352f01067750e1a63258a75e3e52a__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__impl__FixedString_2048_1_1_bnet__impl__StdAllocator_char___bnet__HttpResponseInfo_____CopyableCallable__lambda_850352f01067750e1a63258a75e3e52a__,
                1,
                true,
                false,
                0xB464D4168CB296B3,
                0xB464D4168CB296B3 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__impl__FixedString_2048_1_1_bnet__impl__StdAllocator_char___bnet__"
              "HttpResponseInfo_____ICallableBase",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__impl__FixedString_2048_1_1_bnet__impl__StdAllocator_char___bnet__HttpResponseInfo_____ICallableBase,
                1,
                true,
                false,
                0x92E1EABB421C34A1,
                0x92E1EABB421C34A1 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__impl__FixedString_2048_1_1_bnet__impl__StdAllocator_char___bnet__"
              "HttpResponseInfo_____ICopyableCallable",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__impl__FixedString_2048_1_1_bnet__impl__StdAllocator_char___bnet__HttpResponseInfo_____ICopyableCallable,
                1,
                true,
                false,
                0xBE1174AFD0C9B0D5,
                0xBE1174AFD0C9B0D5 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CallableBase_bnet_std__"
              "detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____ICopyableCallable__lambda_"
              "04364feec46ca23c904cf67120bbb977__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____ICopyableCallable__lambda_04364feec46ca23c904cf67120bbb977__,
                1,
                true,
                false,
                0x6B18DD44DD87DEB6,
                0x6B18DD44DD87DEB6 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CallableBase_bnet_std__"
              "detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____ICopyableCallable__lambda_"
              "084b388a05d378e142dad9a3c2e195ed__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____ICopyableCallable__lambda_084b388a05d378e142dad9a3c2e195ed__,
                1,
                true,
                false,
                0x2CF8A97376D468F4,
                0x2CF8A97376D468F4 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CallableBase_bnet_std__"
              "detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____ICopyableCallable__lambda_"
              "11d18c60610d650d2f78796d0d278e87__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____ICopyableCallable__lambda_11d18c60610d650d2f78796d0d278e87__,
                1,
                true,
                false,
                0xA009F1A873B4E0DB,
                0xA009F1A873B4E0DB },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CallableBase_bnet_std__"
              "detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____ICopyableCallable__lambda_"
              "133c1da527c611c9dcda295aefdf806d__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____ICopyableCallable__lambda_133c1da527c611c9dcda295aefdf806d__,
                1,
                true,
                false,
                0x489112862D2C248C,
                0x489112862D2C248C },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CallableBase_bnet_std__"
              "detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____ICopyableCallable__lambda_"
              "1656df761702a34a262b091507cce5f7__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____ICopyableCallable__lambda_1656df761702a34a262b091507cce5f7__,
                1,
                true,
                false,
                0x161F802C79621492,
                0x161F802C79621492 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CallableBase_bnet_std__"
              "detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____ICopyableCallable__lambda_"
              "3be0cd93eee1a525d5980446f7145a43__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____ICopyableCallable__lambda_3be0cd93eee1a525d5980446f7145a43__,
                1,
                true,
                false,
                0xC9266DF68C63130E,
                0xC9266DF68C63130E },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CallableBase_bnet_std__"
              "detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____ICopyableCallable__lambda_"
              "41fd7ee57d994a684c6bd214f348446e__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____ICopyableCallable__lambda_41fd7ee57d994a684c6bd214f348446e__,
                1,
                true,
                false,
                0x9114C896A71019F8,
                0x9114C896A71019F8 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CallableBase_bnet_std__"
              "detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____ICopyableCallable__lambda_"
              "4d412f9360f2e770764471adcb40583d__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____ICopyableCallable__lambda_4d412f9360f2e770764471adcb40583d__,
                1,
                true,
                false,
                0x394998F96720062A,
                0x394998F96720062A },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CallableBase_bnet_std__"
              "detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____ICopyableCallable__lambda_"
              "60f66320e7ff53969a066e9bb5390d87__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____ICopyableCallable__lambda_60f66320e7ff53969a066e9bb5390d87__,
                1,
                true,
                false,
                0x2ED9542E7C7D2487,
                0x2ED9542E7C7D2487 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CallableBase_bnet_std__"
              "detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____ICopyableCallable__lambda_"
              "6923c7db47795dd1ace1b80563a447ad__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____ICopyableCallable__lambda_6923c7db47795dd1ace1b80563a447ad__,
                1,
                true,
                false,
                0x8ACF8FC9843C7D91,
                0x8ACF8FC9843C7D91 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CallableBase_bnet_std__"
              "detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____ICopyableCallable__lambda_"
              "7c6a748cf7ef983a0d58de9288ce9768__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____ICopyableCallable__lambda_7c6a748cf7ef983a0d58de9288ce9768__,
                1,
                true,
                false,
                0x49EC86FDBB95D78C,
                0xA3842E59A49A0391 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CallableBase_bnet_std__"
              "detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____ICopyableCallable__lambda_"
              "81362fefa0bafdc97634a2e2e71c0582__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____ICopyableCallable__lambda_81362fefa0bafdc97634a2e2e71c0582__,
                1,
                true,
                false,
                0xA3842E59A49A0391,
                0xA3842E59A49A0391 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CallableBase_bnet_std__"
              "detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____ICopyableCallable__lambda_"
              "84ba32da379f1a5a62094d61327152df__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____ICopyableCallable__lambda_84ba32da379f1a5a62094d61327152df__,
                1,
                true,
                false,
                0x416A28EAFEC778D9,
                0x416A28EAFEC778D9 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CallableBase_bnet_std__"
              "detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____ICopyableCallable__lambda_"
              "996cdf0862a56af86372b0f56da3e7fc__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____ICopyableCallable__lambda_996cdf0862a56af86372b0f56da3e7fc__,
                1,
                true,
                false,
                0xE498733ED745A773,
                0xE498733ED745A773 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CallableBase_bnet_std__"
              "detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____ICopyableCallable__lambda_"
              "9cc4381cb528551df1adb7b5fc690a8e__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____ICopyableCallable__lambda_9cc4381cb528551df1adb7b5fc690a8e__,
                1,
                true,
                false,
                0xEBF2B47BE77D6615,
                0xEBF2B47BE77D6615 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CallableBase_bnet_std__"
              "detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____ICopyableCallable__lambda_"
              "adea97f238d027e01a467b281ee4d039__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____ICopyableCallable__lambda_adea97f238d027e01a467b281ee4d039__,
                1,
                true,
                false,
                0xBCB0C02C13F7A78B,
                0xBCB0C02C13F7A78B },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CallableBase_bnet_std__"
              "detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____ICopyableCallable__lambda_"
              "af1c5628e4452240cdaa04843329f091__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____ICopyableCallable__lambda_af1c5628e4452240cdaa04843329f091__,
                1,
                true,
                false,
                0xAC2F3BF6816BE81F,
                0xAC2F3BF6816BE81F },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CallableBase_bnet_std__"
              "detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____ICopyableCallable__lambda_"
              "c52bf3fa64981bb2fac1cf8941423930__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____ICopyableCallable__lambda_c52bf3fa64981bb2fac1cf8941423930__,
                1,
                true,
                false,
                0xC2A6C608869DF100,
                0xC2A6C608869DF100 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CallableBase_bnet_std__"
              "detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____ICopyableCallable__lambda_"
              "d4e662662591968f723ad2e6b67bd457__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____ICopyableCallable__lambda_d4e662662591968f723ad2e6b67bd457__,
                1,
                true,
                false,
                0xFD601516EAF7B749,
                0xFD601516EAF7B749 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CallableBase_bnet_std__"
              "detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____ICopyableCallable__lambda_"
              "ec7833b5bfb3ef55e5ada91b58a80c43__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____ICopyableCallable__lambda_ec7833b5bfb3ef55e5ada91b58a80c43__,
                1,
                true,
                false,
                0x4AFE1257E0179659,
                0x4AFE1257E0179659 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_"
              "04364feec46ca23c904cf67120bbb977__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_04364feec46ca23c904cf67120bbb977__,
                1,
                true,
                false,
                0x9B8C32812837B219,
                0x9B8C32812837B219 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_"
              "084b388a05d378e142dad9a3c2e195ed__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_084b388a05d378e142dad9a3c2e195ed__,
                1,
                true,
                false,
                0x4DB1B30826132C5F,
                0x4DB1B30826132C5F },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_"
              "11d18c60610d650d2f78796d0d278e87__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_11d18c60610d650d2f78796d0d278e87__,
                1,
                true,
                false,
                0x924572B607945ECC,
                0x924572B607945ECC },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_"
              "133c1da527c611c9dcda295aefdf806d__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_133c1da527c611c9dcda295aefdf806d__,
                1,
                true,
                false,
                0xD7C1937BD0F184AB,
                0xD7C1937BD0F184AB },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_"
              "1656df761702a34a262b091507cce5f7__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_1656df761702a34a262b091507cce5f7__,
                1,
                true,
                false,
                0x601C6088056044F9,
                0x601C6088056044F9 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_"
              "3be0cd93eee1a525d5980446f7145a43__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_3be0cd93eee1a525d5980446f7145a43__,
                1,
                true,
                false,
                0x2C6AEA46B5ACF579,
                0x2C6AEA46B5ACF579 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_"
              "41fd7ee57d994a684c6bd214f348446e__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_41fd7ee57d994a684c6bd214f348446e__,
                1,
                true,
                false,
                0x68B6226D15C7BA4B,
                0x68B6226D15C7BA4B },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_"
              "4d412f9360f2e770764471adcb40583d__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_4d412f9360f2e770764471adcb40583d__,
                1,
                true,
                false,
                0xAD255EEFA7D55715,
                0xAD255EEFA7D55715 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_"
              "60f66320e7ff53969a066e9bb5390d87__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_60f66320e7ff53969a066e9bb5390d87__,
                1,
                true,
                false,
                0x25965B691982FBB0,
                0x25965B691982FBB0 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_"
              "6923c7db47795dd1ace1b80563a447ad__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_6923c7db47795dd1ace1b80563a447ad__,
                1,
                true,
                false,
                0x81694D9D81D9123E,
                0x81694D9D81D9123E },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_"
              "7c6a748cf7ef983a0d58de9288ce9768__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_7c6a748cf7ef983a0d58de9288ce9768__,
                1,
                true,
                false,
                0xC8CDF97A0C65B1F7,
                0x707FEA3DBDA506EA },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_"
              "81362fefa0bafdc97634a2e2e71c0582__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_81362fefa0bafdc97634a2e2e71c0582__,
                1,
                true,
                false,
                0x707FEA3DBDA506EA,
                0x707FEA3DBDA506EA },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_"
              "84ba32da379f1a5a62094d61327152df__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_84ba32da379f1a5a62094d61327152df__,
                1,
                true,
                false,
                0x58EF21C37D84D92A,
                0x58EF21C37D84D92A },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_"
              "996cdf0862a56af86372b0f56da3e7fc__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_996cdf0862a56af86372b0f56da3e7fc__,
                1,
                true,
                false,
                0x9063FC29619C8394,
                0x9063FC29619C8394 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_"
              "9cc4381cb528551df1adb7b5fc690a8e__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_9cc4381cb528551df1adb7b5fc690a8e__,
                1,
                true,
                false,
                0x9263813B8FE16D9E,
                0x9263813B8FE16D9E },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_"
              "adea97f238d027e01a467b281ee4d039__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_adea97f238d027e01a467b281ee4d039__,
                1,
                true,
                false,
                0x9AFE76650956BF04,
                0x9AFE76650956BF04 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_"
              "af1c5628e4452240cdaa04843329f091__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_af1c5628e4452240cdaa04843329f091__,
                1,
                true,
                false,
                0x5059643DF319E3E8,
                0x5059643DF319E3E8 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_"
              "c52bf3fa64981bb2fac1cf8941423930__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_c52bf3fa64981bb2fac1cf8941423930__,
                1,
                true,
                false,
                0xC9F579D636DC0E63,
                0xC9F579D636DC0E63 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_"
              "d4e662662591968f723ad2e6b67bd457__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_d4e662662591968f723ad2e6b67bd457__,
                1,
                true,
                false,
                0xD06ED1E835A1D61A,
                0xD06ED1E835A1D61A },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_"
              "ec7833b5bfb3ef55e5ada91b58a80c43__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_ec7833b5bfb3ef55e5ada91b58a80c43__,
                1,
                true,
                false,
                0x17A735AE2BF920B2,
                0x17A735AE2BF920B2 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____ICallableBase",
                &RE::RTTI::bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____ICallableBase,
                1,
                true,
                false,
                0xF1B2357084E59BCA,
                0xF1B2357084E59BCA },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____ICopyableCallable",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____ICopyableCallable,
                1,
                true,
                false,
                0x299FCDFB7FCDFCAE,
                0x299FCDFB7FCDFCAE },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bool_bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__"
              "FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bool_bnet__HttpResponseInfo_____ICopyableCallable__lambda_"
              "463900ed92a2f8fa13b2115620e21f94__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bool_bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bool_bnet__HttpResponseInfo_____ICopyableCallable__lambda_463900ed92a2f8fa13b2115620e21f94__,
                1,
                true,
                false,
                0x84002ECD8E69D5D3,
                0x84002ECD8E69D5D3 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bool_bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__"
              "FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bool_bnet__HttpResponseInfo_____ICopyableCallable__lambda_"
              "b74693073e62dfe3900e7755047d3b0e__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bool_bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bool_bnet__HttpResponseInfo_____ICopyableCallable__lambda_b74693073e62dfe3900e7755047d3b0e__,
                1,
                true,
                false,
                0x9AD8F684705B4802,
                0x9AD8F684705B4802 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bool_bnet__HttpResponseInfo_____CopyableCallable__lambda_"
              "463900ed92a2f8fa13b2115620e21f94__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bool_bnet__HttpResponseInfo_____CopyableCallable__lambda_463900ed92a2f8fa13b2115620e21f94__,
                1,
                true,
                false,
                0x35B29CB2AB6AFFE8,
                0x35B29CB2AB6AFFE8 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bool_bnet__HttpResponseInfo_____CopyableCallable__lambda_"
              "b74693073e62dfe3900e7755047d3b0e__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bool_bnet__HttpResponseInfo_____CopyableCallable__lambda_b74693073e62dfe3900e7755047d3b0e__,
                1,
                true,
                false,
                0xAA076FEFD1B8B5CD,
                0xAA076FEFD1B8B5CD },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bool_bnet__HttpResponseInfo_____ICallableBase",
                &RE::RTTI::bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bool_bnet__HttpResponseInfo_____ICallableBase,
                1,
                true,
                false,
                0xDD277831C736B572,
                0xDD277831C736B572 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bool_bnet__HttpResponseInfo_____ICopyableCallable",
                &RE::RTTI::bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bool_bnet__HttpResponseInfo_____ICopyableCallable,
                1,
                true,
                false,
                0x1DAE335E6D680176,
                0x1DAE335E6D680176 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__ChunkUploadedResult__bnet__HttpResponseInfo_____"
              "CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__ChunkUploadedResult__bnet__"
              "HttpResponseInfo_____ICopyableCallable__lambda_d7df5299aa0dfb1534894b6ffcff0625__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__ChunkUploadedResult__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__ChunkUploadedResult__bnet__HttpResponseInfo_____ICopyableCallable__lambda_d7df5299aa0dfb1534894b6ffcff0625__,
                1,
                true,
                false,
                0x6C562E082663F477,
                0x6C562E082663F477 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__ChunkUploadedResult__bnet__HttpResponseInfo_____"
              "CopyableCallable__lambda_d7df5299aa0dfb1534894b6ffcff0625__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__ChunkUploadedResult__bnet__HttpResponseInfo_____CopyableCallable__lambda_d7df5299aa0dfb1534894b6ffcff0625__,
                1,
                true,
                false,
                0x3DD3296250A58614,
                0x3DD3296250A58614 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__ChunkUploadedResult__bnet__HttpResponseInfo_____"
              "ICallableBase",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__ChunkUploadedResult__bnet__HttpResponseInfo_____ICallableBase,
                1,
                true,
                false,
                0x8E14604DBD2405D4,
                0x8E14604DBD2405D4 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__ChunkUploadedResult__bnet__HttpResponseInfo_____"
              "ICopyableCallable",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__ChunkUploadedResult__bnet__HttpResponseInfo_____ICopyableCallable,
                1,
                true,
                false,
                0x87B908CAD0974278,
                0x87B908CAD0974278 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____"
              "CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo____"
              "_ICopyableCallable__lambda_1e115a34fa92652d7d9402011643d019__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____ICopyableCallable__lambda_1e115a34fa92652d7d9402011643d019__,
                1,
                true,
                false,
                0xCCDE5F682D85F0B2,
                0xCCDE5F682D85F0B2 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____"
              "CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo____"
              "_ICopyableCallable__lambda_2b76ba565249035e0e0b9371d08c8fe7__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____ICopyableCallable__lambda_2b76ba565249035e0e0b9371d08c8fe7__,
                1,
                true,
                false,
                0x2C3F602FEAF66323,
                0x2C3F602FEAF66323 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____"
              "CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo____"
              "_ICopyableCallable__lambda_7c37f3bf68b03652d4d832adc8cadd47__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____ICopyableCallable__lambda_7c37f3bf68b03652d4d832adc8cadd47__,
                1,
                true,
                false,
                0xDF9C1FEBDD9C22B6,
                0xDF9C1FEBDD9C22B6 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____"
              "CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo____"
              "_ICopyableCallable__lambda_f6cd55725bab799c0df422d8ec2e2b8b__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____ICopyableCallable__lambda_f6cd55725bab799c0df422d8ec2e2b8b__,
                1,
                true,
                false,
                0xC8539F1A4A3245A8,
                0xC8539F1A4A3245A8 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____"
              "CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo____"
              "_ICopyableCallable__lambda_fdb04e1446b41b3a03dc00eeab0c0a2e__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____ICopyableCallable__lambda_fdb04e1446b41b3a03dc00eeab0c0a2e__,
                1,
                true,
                false,
                0xB7527C877192FEEA,
                0xBDF5931D8144A794 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____"
              "CopyableCallable__lambda_1e115a34fa92652d7d9402011643d019__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____CopyableCallable__lambda_1e115a34fa92652d7d9402011643d019__,
                1,
                true,
                false,
                0x87085D2C264C1894,
                0x87085D2C264C1894 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____"
              "CopyableCallable__lambda_2b76ba565249035e0e0b9371d08c8fe7__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____CopyableCallable__lambda_2b76ba565249035e0e0b9371d08c8fe7__,
                1,
                true,
                false,
                0x707C62BE2B762311,
                0x707C62BE2B762311 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____"
              "CopyableCallable__lambda_7c37f3bf68b03652d4d832adc8cadd47__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____CopyableCallable__lambda_7c37f3bf68b03652d4d832adc8cadd47__,
                1,
                true,
                false,
                0x5DE4BBAD2CA8C4C4,
                0x5DE4BBAD2CA8C4C4 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____"
              "CopyableCallable__lambda_f6cd55725bab799c0df422d8ec2e2b8b__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____CopyableCallable__lambda_f6cd55725bab799c0df422d8ec2e2b8b__,
                1,
                true,
                false,
                0xBBDF9E2D4A548DCA,
                0xBBDF9E2D4A548DCA },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____"
              "CopyableCallable__lambda_fdb04e1446b41b3a03dc00eeab0c0a2e__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____CopyableCallable__lambda_fdb04e1446b41b3a03dc00eeab0c0a2e__,
                1,
                true,
                false,
                0xF134B5A055F0B6A4,
                0x2ABE37C65E76CA2A },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____"
              "ICallableBase",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____ICallableBase,
                1,
                true,
                false,
                0x32C61CB23E37ED57,
                0x32C61CB23E37ED57 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____"
              "ICopyableCallable",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____ICopyableCallable,
                1,
                true,
                false,
                0xC8DCF0DBF87C36E3,
                0xC8DCF0DBF87C36E3 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__ErrorParamsconst____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__"
              "attrib__Copyable_void_bnet__ErrorParamsconst____ICopyableCallable__lambda_bbfd5e8558b619ffb79bd8e12735f62e__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__ErrorParamsconst____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__ErrorParamsconst____ICopyableCallable__lambda_bbfd5e8558b619ffb79bd8e12735f62e__,
                1,
                true,
                false,
                0xB108EB41E1E28CED,
                0xDB79D7020C401894 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__ErrorParamsconst____CopyableCallable__lambda_bbfd5e8558b619ffb79bd8e12735f62e__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__ErrorParamsconst____CopyableCallable__lambda_bbfd5e8558b619ffb79bd8e12735f62e__,
                1,
                true,
                false,
                0x1394C594E6FD120A,
                0xA1C4BF3D388945BB },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__ErrorParamsconst____ICallableBase",
                &RE::RTTI::bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__ErrorParamsconst____ICallableBase,
                1,
                true,
                false,
                0x7343AA87EB6D7CE2,
                0x7343AA87EB6D7CE2 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__ErrorParamsconst____ICopyableCallable",
                &RE::RTTI::bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__ErrorParamsconst____ICopyableCallable,
                1,
                true,
                false,
                0xD6D73B3B6BE3ABBE,
                0xD6D73B3B6BE3ABBE },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__LogParamsconst____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib_"
              "_Copyable_void_bnet__LogParamsconst____ICopyableCallable_void___bnet__LogParamsconst__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__LogParamsconst____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__LogParamsconst____ICopyableCallable_void___bnet__LogParamsconst__,
                1,
                true,
                false,
                0xC945AAD852F2CB1A,
                0xC945AAD852F2CB1A },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__LogParamsconst____CopyableCallable_void___bnet__LogParamsconst__",
                &RE::RTTI::bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__LogParamsconst____CopyableCallable_void___bnet__LogParamsconst__,
                1,
                true,
                false,
                0x9196D00896465781,
                0x9196D00896465781 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__LogParamsconst____ICallableBase",
                &RE::RTTI::bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__LogParamsconst____ICallableBase,
                1,
                true,
                false,
                0x1147A7A8272D82FA,
                0x1147A7A8272D82FA },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__LogParamsconst____ICopyableCallable",
                &RE::RTTI::bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__LogParamsconst____ICopyableCallable,
                1,
                true,
                false,
                0x56C8ECD6ABB6050E,
                0x56C8ECD6ABB6050E },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_void____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_"
              "void____ICopyableCallable__lambda_13d2e06e1fac2400d44b33ed03b580d5__",
                &RE::RTTI::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_void____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_void____ICopyableCallable__lambda_13d2e06e1fac2400d44b33ed03b580d5__,
                1,
                true,
                false,
                0xDB1E4694608D04DA,
                0xDB1E4694608D04DA },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_void____CopyableCallable__lambda_13d2e06e1fac2400d44b33ed03b580d5__",
                &RE::RTTI::bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_void____CopyableCallable__lambda_13d2e06e1fac2400d44b33ed03b580d5__,
                1,
                true,
                false,
                0x5692F63700E2A3FF,
                0x5692F63700E2A3FF },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_void____ICallableBase",
                &RE::RTTI::bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_void____ICallableBase,
                1,
                true,
                false,
                0xC3E53113FF0D59D8,
                0xC3E53113FF0D59D8 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_void____ICopyableCallable",
                &RE::RTTI::bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_void____ICopyableCallable,
                1,
                true,
                false,
                0x11DBA9278D60B6D4,
                0x11DBA9278D60B6D4 },
            { "bool___TextureCreator__createTask_", &RE::RTTI::bool___TextureCreator__createTask_, 1, true, false, 0x5D962927CB7A7632, 0x5D962927CB7A7632 },
            { "bps__client__BIEventClient__BulkEventsResult", &RE::RTTI::bps__client__BIEventClient__BulkEventsResult, 1, true, false, 0xCA8E705D6494611C, 0xCA8E705D6494611C },
            { "bps__client__BIEventClient__CreateSessionResult",
                &RE::RTTI::bps__client__BIEventClient__CreateSessionResult,
                1,
                true,
                false,
                0xBEC4544F540D39A3,
                0xBEC4544F540D39A3 },
            { "bps__client__BIGatewayResult_bps__client__BIEventClient__kResultNameBulkSend_",
                &RE::RTTI::bps__client__BIGatewayResult_bps__client__BIEventClient__kResultNameBulkSend_,
                1,
                true,
                false,
                0xF801C5D2007986A6,
                0xF801C5D2007986A6 },
            { "bps__client__BIGatewayResult_bps__client__BIEventClient__kResultNameCreate_",
                &RE::RTTI::bps__client__BIGatewayResult_bps__client__BIEventClient__kResultNameCreate_,
                1,
                true,
                false,
                0x12EE5B82099CC32C,
                0x12EE5B82099CC32C },
            { "bps__client__BaseRequestImpl", &RE::RTTI::bps__client__BaseRequestImpl, 1, true, false, 0xF82E05050A846305, 0xF82E05050A846305 },
            { "bps__client__RequestImpl_bps__client__BIEventClient__BulkEventsResult_std__function_void_bps__client__BIEventClient__BulkEventsResult___bps__client__"
              "BIGatewayErrorCode_bps__client__DefaultEvaluator_",
                &RE::RTTI::
                    bps__client__RequestImpl_bps__client__BIEventClient__BulkEventsResult_std__function_void_bps__client__BIEventClient__BulkEventsResult___bps__client__BIGatewayErrorCode_bps__client__DefaultEvaluator_,
                1,
                true,
                false,
                0xD6C14E937149AF08,
                0xD6C14E937149AF08 },
            { "bps__client__RequestImpl_bps__client__BIEventClient__CreateSessionResult_std__function_void_bps__client__BIEventClient__CreateSessionResult___bps__client__"
              "BIGatewayErrorCode_bps__client__DefaultEvaluator_",
                &RE::RTTI::
                    bps__client__RequestImpl_bps__client__BIEventClient__CreateSessionResult_std__function_void_bps__client__BIEventClient__CreateSessionResult___bps__client__BIGatewayErrorCode_bps__client__DefaultEvaluator_,
                1,
                true,
                false,
                0x7B6FCE826D22F56A,
                0x7B6FCE826D22F56A },
            { "bps__client__RequestShortCircuitImpl_bps__client__BIEventClient__BulkEventsResult_std__function_void_bps__client__BIEventClient__BulkEventsResult___bps__client__"
              "BIGatewayErrorCode_bps__client__DefaultEvaluator_",
                &RE::RTTI::
                    bps__client__RequestShortCircuitImpl_bps__client__BIEventClient__BulkEventsResult_std__function_void_bps__client__BIEventClient__BulkEventsResult___bps__client__BIGatewayErrorCode_bps__client__DefaultEvaluator_,
                1,
                true,
                false,
                0xDCB2014816908B35,
                0xDCB2014816908B35 },
            { "bps__client__Services", &RE::RTTI::bps__client__Services, 1, true, false, 0x93C29FA21D73E65B, 0x93C29FA21D73E65B },
            { "bps__client__WebResult_bps__client__BIGatewayErrorCode_0_bps__client__BIEventClient__kResultNameBulkSend_",
                &RE::RTTI::bps__client__WebResult_bps__client__BIGatewayErrorCode_0_bps__client__BIEventClient__kResultNameBulkSend_,
                1,
                true,
                false,
                0xF813F1CB544451D2,
                0xF813F1CB544451D2 },
            { "bps__client__WebResult_bps__client__BIGatewayErrorCode_0_bps__client__BIEventClient__kResultNameCreate_",
                &RE::RTTI::bps__client__WebResult_bps__client__BIGatewayErrorCode_0_bps__client__BIEventClient__kResultNameCreate_,
                1,
                true,
                false,
                0x2CFBE9A598945898,
                0x2CFBE9A598945898 },
            { "bps__shared__PlatformResult_bps__client__BIGatewayErrorCode_0_bps__client__BIEventClient__kResultNameBulkSend_",
                &RE::RTTI::bps__shared__PlatformResult_bps__client__BIGatewayErrorCode_0_bps__client__BIEventClient__kResultNameBulkSend_,
                1,
                true,
                false,
                0x9B8AE3073E63D7F9,
                0x9B8AE3073E63D7F9 },
            { "bps__shared__PlatformResult_bps__client__BIGatewayErrorCode_0_bps__client__BIEventClient__kResultNameCreate_",
                &RE::RTTI::bps__shared__PlatformResult_bps__client__BIGatewayErrorCode_0_bps__client__BIEventClient__kResultNameCreate_,
                1,
                true,
                false,
                0x0269022525C4DB3B,
                0x0269022525C4DB3B },
            { "downloadConfirmResetCallback", &RE::RTTI::downloadConfirmResetCallback, 1, true, false, 0xF26A72A80685F344, 0xF26A72A80685F344 },
            { "nlohmann__detail__exception", &RE::RTTI::nlohmann__detail__exception, 1, true, false, 0x964F43B5D2F503C2, 0x964F43B5D2F503C2 },
            { "nlohmann__detail__input_adapter_protocol", &RE::RTTI::nlohmann__detail__input_adapter_protocol, 1, true, false, 0x0C575590F6695861, 0x0C575590F6695861 },
            { "nlohmann__detail__input_buffer_adapter", &RE::RTTI::nlohmann__detail__input_buffer_adapter, 1, true, false, 0x4CD4625A3ECD1F9E, 0x4CD4625A3ECD1F9E },
            { "nlohmann__detail__out_of_range", &RE::RTTI::nlohmann__detail__out_of_range, 1, true, false, 0xBD8C736556D4CB2F, 0xBD8C736556D4CB2F },
            { "nlohmann__detail__output_adapter_protocol_char_",
                &RE::RTTI::nlohmann__detail__output_adapter_protocol_char_,
                1,
                true,
                false,
                0x975825E0CDBFBD13,
                0x975825E0CDBFBD13 },
            { "nlohmann__detail__output_string_adapter_char_std__basic_string_char_std__char_traits_char__std__allocator_char___",
                &RE::RTTI::nlohmann__detail__output_string_adapter_char_std__basic_string_char_std__char_traits_char__std__allocator_char___,
                1,
                true,
                false,
                0x452FBFA133A86D02,
                0x452FBFA133A86D02 },
            { "nlohmann__detail__parse_error", &RE::RTTI::nlohmann__detail__parse_error, 1, true, false, 0x9FA9635A61556EFD, 0x9FA9635A61556EFD },
            { "std___Binder_std___Unforced_bool_SearchPage____void__SearchPage_",
                &RE::RTTI::std___Binder_std___Unforced_bool_SearchPage____void__SearchPage_,
                1,
                true,
                false,
                0x424B8C3AD198287F,
                0x424B8C3AD198287F },
            { "std___Binder_std___Unforced_void_DownloadProgressBar____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__"
              "allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__DownloadProgressBar_std___Ph_1_const_std___Ph_2_const_std___Ph_3_"
              "const_",
                &RE::RTTI::
                    std___Binder_std___Unforced_void_DownloadProgressBar____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__DownloadProgressBar_std___Ph_1_const_std___Ph_2_const_std___Ph_3_const_,
                1,
                true,
                false,
                0x9DA1639CA2515E21,
                0x9DA1639CA2515E21 },
            { "std___Binder_std___Unforced_void_DownloadingPopUp____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_"
              "MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__DownloadingPopUp_std___Ph_1_const_std___Ph_2_const_std___Ph_3_const_",
                &RE::RTTI::
                    std___Binder_std___Unforced_void_DownloadingPopUp____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__DownloadingPopUp_std___Ph_1_const_std___Ph_2_const_std___Ph_3_const_,
                1,
                true,
                false,
                0x0240234C95AF0F8B,
                0x0240234C95AF0F8B },
            { "std___Binder_std___Unforced_void_FilterSideBar____void__FilterSideBar_",
                &RE::RTTI::std___Binder_std___Unforced_void_FilterSideBar____void__FilterSideBar_,
                1,
                true,
                false,
                0x577ACE5A39DEE6C7,
                0x577ACE5A39DEE6C7 },
            { "std___Binder_std___Unforced_void_LoadOrderArchive____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_"
              "MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__LoadOrderArchive_std___Ph_1_const_std___Ph_2_const_std___Ph_3_const_",
                &RE::RTTI::
                    std___Binder_std___Unforced_void_LoadOrderArchive____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__LoadOrderArchive_std___Ph_1_const_std___Ph_2_const_std___Ph_3_const_,
                1,
                true,
                false,
                0xC8E467B4FA578453,
                0xC8E467B4FA578453 },
            { "std___Binder_std___Unforced_void_LoadOrderArchive____void__LoadOrderArchive_",
                &RE::RTTI::std___Binder_std___Unforced_void_LoadOrderArchive____void__LoadOrderArchive_,
                1,
                true,
                false,
                0x61D6E9037032F26F,
                0x61D6E9037032F26F },
            { "std___Binder_std___Unforced_void_LoadOrderBox____void__LoadOrderBox_",
                &RE::RTTI::std___Binder_std___Unforced_void_LoadOrderBox____void__LoadOrderBox_,
                1,
                true,
                false,
                0xFA8FF1803EC9426C,
                0xFA8FF1803EC9426C },
            { "std___Binder_std___Unforced_void_LoadOrder____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_"
              "MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__LoadOrder_std___Ph_1_const_std___Ph_2_const_std___Ph_3_const_",
                &RE::RTTI::
                    std___Binder_std___Unforced_void_LoadOrder____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__LoadOrder_std___Ph_1_const_std___Ph_2_const_std___Ph_3_const_,
                1,
                true,
                false,
                0x91B13DFAEF9694F1,
                0x91B13DFAEF9694F1 },
            { "std___Binder_std___Unforced_void_LoadOrder____void__LoadOrder_",
                &RE::RTTI::std___Binder_std___Unforced_void_LoadOrder____void__LoadOrder_,
                1,
                true,
                false,
                0x3A73AD3650034FD9,
                0x3A73AD3650034FD9 },
            { "std___Binder_std___Unforced_void_MissingContent____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_"
              "MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__MissingContent_std___Ph_1_const_std___Ph_2_const_std___Ph_3_const_",
                &RE::RTTI::
                    std___Binder_std___Unforced_void_MissingContent____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__MissingContent_std___Ph_1_const_std___Ph_2_const_std___Ph_3_const_,
                1,
                true,
                false,
                0x4BC2414E1EE62926,
                0x4BC2414E1EE62926 },
            { "std___Binder_std___Unforced_void_OfflineLoadOrder____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_"
              "MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__OfflineLoadOrder_std___Ph_1_const_std___Ph_2_const_std___Ph_3_const_",
                &RE::RTTI::
                    std___Binder_std___Unforced_void_OfflineLoadOrder____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__OfflineLoadOrder_std___Ph_1_const_std___Ph_2_const_std___Ph_3_const_,
                1,
                true,
                false,
                0x7BFCEE80912E5D8A,
                0x7BFCEE80912E5D8A },
            { "std___Binder_std___Unforced_void_OfflineLoadOrder____void__OfflineLoadOrder_",
                &RE::RTTI::std___Binder_std___Unforced_void_OfflineLoadOrder____void__OfflineLoadOrder_,
                1,
                true,
                false,
                0xCC8B9D945BFD7710,
                0xCC8B9D945BFD7710 },
            { "std___Binder_std___Unforced_void_Options____void__Options_",
                &RE::RTTI::std___Binder_std___Unforced_void_Options____void__Options_,
                1,
                true,
                false,
                0x220B169DF51477C0,
                0x220B169DF51477C0 },
            { "std___Binder_std___Unforced_void_SearchPage____void__SearchPage_",
                &RE::RTTI::std___Binder_std___Unforced_void_SearchPage____void__SearchPage_,
                1,
                true,
                false,
                0xD046EB685E27516E,
                0xD046EB685E27516E },
            { "std___Binder_std___Unforced_void_SearchResultsPage____void__SearchResultsPage_",
                &RE::RTTI::std___Binder_std___Unforced_void_SearchResultsPage____void__SearchResultsPage_,
                1,
                true,
                false,
                0x28395F8286968258,
                0x28395F8286968258 },
            { "std___Binder_std___Unforced_void_SideBar____void__SideBar_",
                &RE::RTTI::std___Binder_std___Unforced_void_SideBar____void__SideBar_,
                1,
                true,
                false,
                0x97207497EFF8582D,
                0x97207497EFF8582D },
            { "std___Binder_std___Unforced_void_StorageSpaceBar____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_"
              "MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__StorageSpaceBar_std___Ph_1_const_std___Ph_2_const_std___Ph_3_const_",
                &RE::RTTI::
                    std___Binder_std___Unforced_void_StorageSpaceBar____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__StorageSpaceBar_std___Ph_1_const_std___Ph_2_const_std___Ph_3_const_,
                1,
                true,
                false,
                0x9036813E6F8F8237,
                0x9036813E6F8F8237 },
            { "std___Binder_std___Unforced_void_UI_Gallery____void__UI_Gallery_",
                &RE::RTTI::std___Binder_std___Unforced_void_UI_Gallery____void__UI_Gallery_,
                1,
                true,
                false,
                0x39DBD01CAB51B9B6,
                0x39DBD01CAB51B9B6 },
            { "std___Binder_std___Unforced_void_UI_Manager____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_"
              "MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__UI_Manager_std___Ph_1_const_std___Ph_2_const_std___Ph_3_const_",
                &RE::RTTI::
                    std___Binder_std___Unforced_void_UI_Manager____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__UI_Manager_std___Ph_1_const_std___Ph_2_const_std___Ph_3_const_,
                1,
                true,
                false,
                0xD1F57121DA360CFB,
                0xD1F57121DA360CFB },
            { "std___Binder_std___Unforced_void_UI_Manager____void__UI_Manager_",
                &RE::RTTI::std___Binder_std___Unforced_void_UI_Manager____void__UI_Manager_,
                1,
                true,
                false,
                0x42AE366F6B693AE7,
                0x42AE366F6B693AE7 },
            { "std___Binder_std___Unforced_void_UI_ScrollingBannerList____void__UI_ScrollingBannerList_",
                &RE::RTTI::std___Binder_std___Unforced_void_UI_ScrollingBannerList____void__UI_ScrollingBannerList_,
                1,
                true,
                false,
                0x43363EED88309561,
                0x43363EED88309561 },
            { "std___Binder_std___Unforced_void_UI_ScrollingList____void__UI_ScrollingList_",
                &RE::RTTI::std___Binder_std___Unforced_void_UI_ScrollingList____void__UI_ScrollingList_,
                1,
                true,
                false,
                0x8EF67EFC0915632F,
                0x8EF67EFC0915632F },
            { "std___Binder_std___Unforced_void_UI_bottomBar____void__UI_bottomBar_",
                &RE::RTTI::std___Binder_std___Unforced_void_UI_bottomBar____void__UI_bottomBar_,
                1,
                true,
                false,
                0xC3C809541C31B751,
                0xC3C809541C31B751 },
            { "std___Binder_std___Unforced_void_UI_detailsPage____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_"
              "MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__UI_detailsPage_std___Ph_1_const_std___Ph_2_const_std___Ph_3_const_",
                &RE::RTTI::
                    std___Binder_std___Unforced_void_UI_detailsPage____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__UI_detailsPage_std___Ph_1_const_std___Ph_2_const_std___Ph_3_const_,
                1,
                true,
                false,
                0x2895B73F333E0241,
                0x2895B73F333E0241 },
            { "std___Binder_std___Unforced_void_UI_detailsPage____void__UI_detailsPage_",
                &RE::RTTI::std___Binder_std___Unforced_void_UI_detailsPage____void__UI_detailsPage_,
                1,
                true,
                false,
                0xEA9322DBCE3ADDC9,
                0xEA9322DBCE3ADDC9 },
            { "std___Binder_std___Unforced_void_UI_topBar____void__UI_topBar_",
                &RE::RTTI::std___Binder_std___Unforced_void_UI_topBar____void__UI_topBar_,
                1,
                true,
                false,
                0xD567071022BBF1AA,
                0xD567071022BBF1AA },
            { "std___Binder_std___Unforced_void_Warning____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_"
              "MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__Warning_std___Ph_1_const_std___Ph_2_const_std___Ph_3_const_",
                &RE::RTTI::
                    std___Binder_std___Unforced_void_Warning____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__Warning_std___Ph_1_const_std___Ph_2_const_std___Ph_3_const_,
                1,
                true,
                false,
                0x72885C04B130BC64,
                0x72885C04B130BC64 },
            { "std___Func_base_bool_TextureCreator__createTask_",
                &RE::RTTI::std___Func_base_bool_TextureCreator__createTask_,
                1,
                true,
                false,
                0xACA9D13934BE54BC,
                0xACA9D13934BE54BC },
            { "std___Func_base_void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BNetStreamStatus_unsignedchar_unsigned__int64_",
                &RE::RTTI::std___Func_base_void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BNetStreamStatus_unsignedchar_unsigned__int64_,
                1,
                true,
                false,
                0x905D5AF01935315E,
                0x905D5AF01935315E },
            { "std___Func_base_void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSContentId_",
                &RE::RTTI::std___Func_base_void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSContentId_,
                1,
                true,
                false,
                0x334924CDFEF4DC94,
                0x334924CDFEF4DC94 },
            { "std___Func_base_void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSUserContentCollectionconst_",
                &RE::RTTI::std___Func_base_void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSUserContentCollectionconst_,
                1,
                true,
                false,
                0x6587164481845E7C,
                0x6587164481845E7C },
            { "std___Func_base_void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__Vccs__BundlePreviewInfo_",
                &RE::RTTI::std___Func_base_void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__Vccs__BundlePreviewInfo_,
                1,
                true,
                false,
                0xF88583E504E06B45,
                0xF88583E504E06B45 },
            { "std___Func_base_void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSFixedString_BSTArrayHeapAllocator_const_",
                &RE::RTTI::std___Func_base_void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSFixedString_BSTArrayHeapAllocator_const_,
                1,
                true,
                false,
                0x4AAEFEC739679B35,
                0x4AAEFEC739679B35 },
            { "std___Func_base_void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContentCollection_BSTArrayHeapAllocator_const_",
                &RE::RTTI::std___Func_base_void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContentCollection_BSTArrayHeapAllocator_const_,
                1,
                true,
                false,
                0x70D25219C1E6F11A,
                0x70D25219C1E6F11A },
            { "std___Func_base_void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__ContentIdResolution_BSTArrayHeapAllocator_const_",
                &RE::RTTI::std___Func_base_void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__ContentIdResolution_BSTArrayHeapAllocator_const_,
                1,
                true,
                false,
                0xB4E3DB3A2FFF792A,
                0xB4E3DB3A2FFF792A },
            { "std___Func_base_void_BSPlatform__BNetResult_unsigned__int64_charconst_std__vector_BSPlatform__BSEntitlementMapping_std__allocator_BSPlatform__BSEntitlementMapping__"
              "_",
                &RE::RTTI::
                    std___Func_base_void_BSPlatform__BNetResult_unsigned__int64_charconst_std__vector_BSPlatform__BSEntitlementMapping_std__allocator_BSPlatform__BSEntitlementMapping___,
                1,
                true,
                false,
                0x40785F7D6AD6B761,
                0x40785F7D6AD6B761 },
            { "std___Func_base_void_BSPlatform__BNetResult_unsigned__int64_std__shared_ptr_void__unsigned__int64_",
                &RE::RTTI::std___Func_base_void_BSPlatform__BNetResult_unsigned__int64_std__shared_ptr_void__unsigned__int64_,
                1,
                true,
                false,
                0xED770A560C693E81,
                0xED770A560C693E81 },
            { "std___Func_base_void_BSTArray_BSPlatform__BSContentId_BSTArrayHeapAllocator_const_",
                &RE::RTTI::std___Func_base_void_BSTArray_BSPlatform__BSContentId_BSTArrayHeapAllocator_const_,
                1,
                true,
                false,
                0xA5C9EFF8BCC06B07,
                0xA5C9EFF8BCC06B07 },
            { "std___Func_base_void_DownloadAll__DownloadAllResult_BSPlatform__BNetResult_unsignedint_",
                &RE::RTTI::std___Func_base_void_DownloadAll__DownloadAllResult_BSPlatform__BNetResult_unsignedint_,
                1,
                true,
                false,
                0x5D6C6ACAE9CFE378,
                0x5D6C6ACAE9CFE378 },
            { "std___Func_base_void_MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__"
              "MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT_",
                &RE::RTTI::
                    std___Func_base_void_MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT_,
                1,
                true,
                false,
                0x0B31B8965CDBA76E,
                0x0B31B8965CDBA76E },
            { "std___Func_base_void_Upsell__UpsellResult_bool_",
                &RE::RTTI::std___Func_base_void_Upsell__UpsellResult_bool_,
                1,
                true,
                false,
                0xA896BBD29714FEB1,
                0xA896BBD29714FEB1 },
            { "std___Func_base_void_bool_", &RE::RTTI::std___Func_base_void_bool_, 1, true, false, 0xFF588AD2591B48BF, 0xFF588AD2591B48BF },
            { "std___Func_base_void_bps__client__BIEventClient__BulkEventsResult_",
                &RE::RTTI::std___Func_base_void_bps__client__BIEventClient__BulkEventsResult_,
                1,
                true,
                false,
                0xF2E92F07AB29DEF4,
                0xF2E92F07AB29DEF4 },
            { "std___Func_base_void_bps__client__BIEventClient__CreateSessionResult_",
                &RE::RTTI::std___Func_base_void_bps__client__BIEventClient__CreateSessionResult_,
                1,
                true,
                false,
                0xD8F8B4E1CFE69A41,
                0xD8F8B4E1CFE69A41 },
            { "std___Func_base_void_charconst_bool_", &RE::RTTI::std___Func_base_void_charconst_bool_, 1, true, false, 0x7F433DE3E5D998F2, 0x7F433DE3E5D998F2 },
            { "std___Func_base_void_cpr__CurlHolder_", &RE::RTTI::std___Func_base_void_cpr__CurlHolder_, 1, true, false, 0xEA8E2DA09F8EA964, 0xEA8E2DA09F8EA964 },
            { "std___Func_base_void_void_", &RE::RTTI::std___Func_base_void_void_, 1, true, false, 0x5F6AA3B8EEBDBB10, 0x5F6AA3B8EEBDBB10 },
            { "std___Func_impl_GameScript____StoryEventArguments_GameScript____FormStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                &RE::RTTI::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____FormStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__,
                1,
                true,
                false,
                0x619A6A2583255762,
                0x619A6A2583255762 },
            { "std___Func_impl_GameScript____StoryEventArguments_GameScript____KeywordStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__UIntStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                &RE::RTTI::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____KeywordStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__,
                1,
                true,
                false,
                0xFA1FF8006E1082EB,
                0xFA1FF8006E1082EB },
            { "std___Func_impl_GameScript____StoryEventArguments_GameScript____LocationStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                &RE::RTTI::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____LocationStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__,
                1,
                true,
                false,
                0x6E2722A4B298E6D7,
                0x6E2722A4B298E6D7 },
            { "std___Func_impl_GameScript____StoryEventArguments_GameScript____LocationStoryEventArgConverter_GameScript__A0x3f7f3736__FormStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                &RE::RTTI::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____LocationStoryEventArgConverter_GameScript__A0x3f7f3736__FormStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__,
                1,
                true,
                false,
                0x58462D8A81727251,
                0x58462D8A81727251 },
            { "std___Func_impl_GameScript____StoryEventArguments_GameScript____LocationStoryEventArgConverter_GameScript__A0x3f7f3736__FormStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                &RE::RTTI::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____LocationStoryEventArgConverter_GameScript__A0x3f7f3736__FormStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__,
                1,
                true,
                false,
                0xE95B90F5947AA510,
                0xE95B90F5947AA510 },
            { "std___Func_impl_GameScript____StoryEventArguments_GameScript____LocationStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                &RE::RTTI::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____LocationStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__,
                1,
                true,
                false,
                0x0242B3D0BADECD6E,
                0x0242B3D0BADECD6E },
            { "std___Func_impl_GameScript____StoryEventArguments_GameScript____LocationStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                &RE::RTTI::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____LocationStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__,
                1,
                true,
                false,
                0x65E36972207D9A19,
                0x65E36972207D9A19 },
            { "std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__BoolStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                &RE::RTTI::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__BoolStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__,
                1,
                true,
                false,
                0xEC38729601955D29,
                0xEC38729601955D29 },
            { "std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                &RE::RTTI::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__,
                1,
                true,
                false,
                0x8F4919C570EC5C11,
                0x8F4919C570EC5C11 },
            { "std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__FormStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                &RE::RTTI::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__FormStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__,
                1,
                true,
                false,
                0xD28EA8A783DE49B3,
                0xD28EA8A783DE49B3 },
            { "std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__FormStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                &RE::RTTI::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__FormStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__,
                1,
                true,
                false,
                0x592F6A818719F76A,
                0x592F6A818719F76A },
            { "std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                &RE::RTTI::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__,
                1,
                true,
                false,
                0xDE7D66E0BC9E0E10,
                0xDE7D66E0BC9E0E10 },
            { "std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__FormStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                &RE::RTTI::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__FormStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__,
                1,
                true,
                false,
                0x92339064E9E67D6C,
                0x92339064E9E67D6C },
            { "std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                &RE::RTTI::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__,
                1,
                true,
                false,
                0x9E761B76439EFED3,
                0x9E761B76439EFED3 },
            { "std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                &RE::RTTI::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__,
                1,
                true,
                false,
                0xBB3150284D16766C,
                0xBB3150284D16766C },
            { "std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__FormStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                &RE::RTTI::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__FormStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__,
                1,
                true,
                false,
                0xC09081DD01D96292,
                0xC09081DD01D96292 },
            { "std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__FormStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                &RE::RTTI::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__FormStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__,
                1,
                true,
                false,
                0x506E25370CB0854B,
                0x506E25370CB0854B },
            { "std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__BoolStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                &RE::RTTI::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__BoolStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__,
                1,
                true,
                false,
                0xFC1BBD372F704923,
                0xFC1BBD372F704923 },
            { "std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                &RE::RTTI::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__,
                1,
                true,
                false,
                0xF955EBCE851424F4,
                0xF955EBCE851424F4 },
            { "std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__FormStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                &RE::RTTI::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__FormStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__,
                1,
                true,
                false,
                0x40EA0B5874B529B5,
                0x40EA0B5874B529B5 },
            { "std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__FormStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                &RE::RTTI::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__FormStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__,
                1,
                true,
                false,
                0x453E472D4A80143A,
                0x453E472D4A80143A },
            { "std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                &RE::RTTI::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__,
                1,
                true,
                false,
                0xCC5E715DBF854E93,
                0xCC5E715DBF854E93 },
            { "std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                &RE::RTTI::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__,
                1,
                true,
                false,
                0xDE66DB5925DB2F36,
                0xDE66DB5925DB2F36 },
            { "std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                &RE::RTTI::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__,
                1,
                true,
                false,
                0xB3D27147C76E9C46,
                0xB3D27147C76E9C46 },
            { "std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                &RE::RTTI::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__,
                1,
                true,
                false,
                0x0D191ADD4AE97B85,
                0x0D191ADD4AE97B85 },
            { "std___Func_impl_GameScript____StoryEventArguments_GameScript____UIntStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                &RE::RTTI::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____UIntStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__,
                1,
                true,
                false,
                0x318C4F30B34795D0,
                0x318C4F30B34795D0 },
            { "std___Func_impl__lambda_06f857225a9ce0a5950eb677f7c96397__BSTThreadScrapSTLAllocator_void__void_ExtraDataList_",
                &RE::RTTI::std___Func_impl__lambda_06f857225a9ce0a5950eb677f7c96397__BSTThreadScrapSTLAllocator_void__void_ExtraDataList_,
                1,
                true,
                false,
                0x5310AF3AA1ABBD97,
                0xDB7A244F1C8C55BA },
            { "std___Func_impl__lambda_08422ee4392915c7c003e4c081005e41__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_unsignedint_float_",
                &RE::RTTI::std___Func_impl__lambda_08422ee4392915c7c003e4c081005e41__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_unsignedint_float_,
                1,
                true,
                false,
                0x423D57A14CC76B8B,
                0xE3B1EA151E5CECED },
            { "std___Func_impl__lambda_0b696036bcf09b35e00412b9076af511__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                &RE::RTTI::std___Func_impl__lambda_0b696036bcf09b35e00412b9076af511__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__,
                1,
                true,
                false,
                0xB9770E7F41E348D0,
                0xCBF2C02502064871 },
            { "std___Func_impl__lambda_11e2f218445018748c5c4bd3b8b32b50__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                &RE::RTTI::std___Func_impl__lambda_11e2f218445018748c5c4bd3b8b32b50__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__,
                1,
                true,
                false,
                0x3ABEAB97E6534449,
                0xDC2F8AF002EDFA01 },
            { "std___Func_impl__lambda_1cd32f9343b5f37c119927f1eac85d05__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                &RE::RTTI::std___Func_impl__lambda_1cd32f9343b5f37c119927f1eac85d05__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__,
                1,
                true,
                false,
                0x9D230FF680FD1281,
                0x968B5341D755735A },
            { "std___Func_impl__lambda_1eb68865f5ae85d9c18376aaed880fa6__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                &RE::RTTI::std___Func_impl__lambda_1eb68865f5ae85d9c18376aaed880fa6__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__,
                1,
                true,
                false,
                0xC0BA862A1520B020,
                0x60B7B8346E40C898 },
            { "std___Func_impl__lambda_2d8aa9f06e0fc7869cc0369a57b2b5b3__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_unsignedint_float_",
                &RE::RTTI::std___Func_impl__lambda_2d8aa9f06e0fc7869cc0369a57b2b5b3__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_unsignedint_float_,
                1,
                true,
                false,
                0x5DA7F1F2B497ED34,
                0x0DAE805D7C89B265 },
            { "std___Func_impl__lambda_4075fa8302de1e15b3d9edc4d45e176e__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                &RE::RTTI::std___Func_impl__lambda_4075fa8302de1e15b3d9edc4d45e176e__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__,
                1,
                true,
                false,
                0x8597C4199D85BD36,
                0x705CADE937C521A9 },
            { "std___Func_impl__lambda_43358c48c03afe7a813de37c254a03ae__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_unsignedint_float_",
                &RE::RTTI::std___Func_impl__lambda_43358c48c03afe7a813de37c254a03ae__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_unsignedint_float_,
                1,
                true,
                false,
                0xA36548A2724CDFAB,
                0xFA32683F2CDD7E27 },
            { "std___Func_impl__lambda_47bbc02a55c6baf7560ded9db57f22b2__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_unsignedint_float_",
                &RE::RTTI::std___Func_impl__lambda_47bbc02a55c6baf7560ded9db57f22b2__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_unsignedint_float_,
                1,
                true,
                false,
                0x49ADC983E1DD44DB,
                0x92EEBC88C2F2BAEC },
            { "std___Func_impl__lambda_4dd7a6596bce9cc88314cc1ff96854d4__BSTThreadScrapSTLAllocator_void__void_ExtraDataList_",
                &RE::RTTI::std___Func_impl__lambda_4dd7a6596bce9cc88314cc1ff96854d4__BSTThreadScrapSTLAllocator_void__void_ExtraDataList_,
                1,
                true,
                false,
                0xAC25C7C04C74FAF1,
                0x42AFD198255F528B },
            { "std___Func_impl__lambda_5729da4102f30924e33327a97707da7d__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_unsignedint_float_",
                &RE::RTTI::std___Func_impl__lambda_5729da4102f30924e33327a97707da7d__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_unsignedint_float_,
                1,
                true,
                false,
                0xB155F3A5868402E7,
                0x6A295A5D7DC98C09 },
            { "std___Func_impl__lambda_71570db2fcdc81ff43c1736ad78c0cd7__BSTThreadScrapSTLAllocator_void__void_ExtraDataList_",
                &RE::RTTI::std___Func_impl__lambda_71570db2fcdc81ff43c1736ad78c0cd7__BSTThreadScrapSTLAllocator_void__void_ExtraDataList_,
                1,
                true,
                false,
                0x6EB309FFC8C4A462,
                0xD7EB82EDF1ACB26B },
            { "std___Func_impl__lambda_76fd139a63c08fa7953b7c80c80bb207__BSTThreadScrapSTLAllocator_void__void_ExtraDataList_",
                &RE::RTTI::std___Func_impl__lambda_76fd139a63c08fa7953b7c80c80bb207__BSTThreadScrapSTLAllocator_void__void_ExtraDataList_,
                1,
                true,
                false,
                0x1EDF1BA31E355B8F,
                0xC1B6419B3CDCD332 },
            { "std___Func_impl__lambda_7e797499a3aaa644f320fbaa5acc2e01__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_BSScript__Object_",
                &RE::RTTI::std___Func_impl__lambda_7e797499a3aaa644f320fbaa5acc2e01__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_BSScript__Object_,
                1,
                true,
                false,
                0x1B6D1865CA3E9D58,
                0x87C87AF02F668EA8 },
            { "std___Func_impl__lambda_82864f39968bae662e113e8a955cf7ee__BSTThreadScrapSTLAllocator_void__void_ExtraDataList_",
                &RE::RTTI::std___Func_impl__lambda_82864f39968bae662e113e8a955cf7ee__BSTThreadScrapSTLAllocator_void__void_ExtraDataList_,
                1,
                true,
                false,
                0x5061F1CF7CEDA737,
                0x78E8EF351AF6F546 },
            { "std___Func_impl__lambda_8e1f1817f98de2119c5daf8e537fbfc5__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_unsignedint_float_",
                &RE::RTTI::std___Func_impl__lambda_8e1f1817f98de2119c5daf8e537fbfc5__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_unsignedint_float_,
                1,
                true,
                false,
                0x0AEB28A4F8191913,
                0xA096B75E0B72417C },
            { "std___Func_impl__lambda_8ec73def180e9ad3385a243423aa86d9__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_BSScript__Object_",
                &RE::RTTI::std___Func_impl__lambda_8ec73def180e9ad3385a243423aa86d9__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_BSScript__Object_,
                1,
                true,
                false,
                0x1A9DE4C2796E10A9,
                0x82BB8A8A2787C767 },
            { "std___Func_impl__lambda_9690aee82f45e0651d4e992548555a6c__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                &RE::RTTI::std___Func_impl__lambda_9690aee82f45e0651d4e992548555a6c__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__,
                1,
                true,
                false,
                0x7A7303F11D78904E,
                0xD23FAA4AA03030C4 },
            { "std___Func_impl__lambda_978129fbe358cfd9f398926944e44ee0__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_BSScript__Object_",
                &RE::RTTI::std___Func_impl__lambda_978129fbe358cfd9f398926944e44ee0__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_BSScript__Object_,
                1,
                true,
                false,
                0xEEADAA2D18354933,
                0x8D7247590FE8AE76 },
            { "std___Func_impl__lambda_b9adcb3fa9d46b9c5968c6e8e692b2a7__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_unsignedint_float_",
                &RE::RTTI::std___Func_impl__lambda_b9adcb3fa9d46b9c5968c6e8e692b2a7__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_unsignedint_float_,
                1,
                true,
                false,
                0x8C964855BCF08A06,
                0xD69D82472C41EBE5 },
            { "std___Func_impl__lambda_ce84d1b1210185931541728085d0d1ea__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                &RE::RTTI::std___Func_impl__lambda_ce84d1b1210185931541728085d0d1ea__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__,
                1,
                true,
                false,
                0xBED35164BDA70CCD,
                0x8C0A13691FF855DB },
            { "std___Func_impl__lambda_d2074e2e2dcc63a4a937e73f1825d524__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_unsignedint_float_",
                &RE::RTTI::std___Func_impl__lambda_d2074e2e2dcc63a4a937e73f1825d524__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_unsignedint_float_,
                1,
                true,
                false,
                0x70C17AF8D2D656E1,
                0x64683D5AF4AC609A },
            { "std___Func_impl__lambda_d82724c8e790e27a839a27bb49b5c3a0__BSTThreadScrapSTLAllocator_void__void_ExtraDataList_",
                &RE::RTTI::std___Func_impl__lambda_d82724c8e790e27a839a27bb49b5c3a0__BSTThreadScrapSTLAllocator_void__void_ExtraDataList_,
                1,
                true,
                false,
                0xCCBCAFBA5E8BD608,
                0x3147F576CF0224B4 },
            { "std___Func_impl__lambda_da11243bc8d0ec6088f45955fb3b82a8__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_unsignedint_float_",
                &RE::RTTI::std___Func_impl__lambda_da11243bc8d0ec6088f45955fb3b82a8__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_unsignedint_float_,
                1,
                true,
                false,
                0x06C13841CD0D44B5,
                0xC19B8D5651C18A97 },
            { "std___Func_impl__lambda_e1e78b59aa2a660451ef6ed324ed15f0__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_unsignedint_float_",
                &RE::RTTI::std___Func_impl__lambda_e1e78b59aa2a660451ef6ed324ed15f0__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_unsignedint_float_,
                1,
                true,
                false,
                0x28CFB380D76744CD,
                0x73280AB063780689 },
            { "std___Func_impl__lambda_e4fda6aeb66b3da57169d17e0646ecc6__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                &RE::RTTI::std___Func_impl__lambda_e4fda6aeb66b3da57169d17e0646ecc6__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__,
                1,
                true,
                false,
                0x6BADEC62D59C7C66,
                0xB6A38A391EDA72E8 },
            { "std___Func_impl__lambda_e5160444bbbf3f7e492a93518625ff6e__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_BSScript__Object_",
                &RE::RTTI::std___Func_impl__lambda_e5160444bbbf3f7e492a93518625ff6e__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_BSScript__Object_,
                1,
                true,
                false,
                0x47EFBE6FBF4A94A7,
                0x4F98DFB3977BCB8C },
            { "std___Func_impl__lambda_e53e2dfdf6ed0c2ab87005fa9dbbe60e__BSTThreadScrapSTLAllocator_void__void_ExtraDataList_",
                &RE::RTTI::std___Func_impl__lambda_e53e2dfdf6ed0c2ab87005fa9dbbe60e__BSTThreadScrapSTLAllocator_void__void_ExtraDataList_,
                1,
                true,
                false,
                0x9278F73ADDE9EEF4,
                0x7420FA11B74274DD },
            { "std___Func_impl__lambda_ef677c0df20d0fcf4c78ef59e904ae93__BSTThreadScrapSTLAllocator_void__void_ExtraDataList_",
                &RE::RTTI::std___Func_impl__lambda_ef677c0df20d0fcf4c78ef59e904ae93__BSTThreadScrapSTLAllocator_void__void_ExtraDataList_,
                1,
                true,
                false,
                0x17C39FDEDE0228F3,
                0x4989B4A4092EA678 },
            { "std___Func_impl__lambda_f03ae36efa0165293925fdd557305a4e__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_BSScript__Object_",
                &RE::RTTI::std___Func_impl__lambda_f03ae36efa0165293925fdd557305a4e__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_BSScript__Object_,
                1,
                true,
                false,
                0x94EEFD503030E766,
                0x3FB3604D30CF49C6 },
            { "std___Func_impl__lambda_f6bd26ddceb840598640cf65f8effa1c__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                &RE::RTTI::std___Func_impl__lambda_f6bd26ddceb840598640cf65f8effa1c__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__,
                1,
                true,
                false,
                0x3E6319837DC17A0A,
                0xDA6B538B2D2D8B34 },
            { "std___Func_impl__lambda_fcbbb3b4fd739755f58a9a2d51b0535b__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_BSScript__Object_",
                &RE::RTTI::std___Func_impl__lambda_fcbbb3b4fd739755f58a9a2d51b0535b__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_BSScript__Object_,
                1,
                true,
                false,
                0x1AB9D6BED0C84AD0,
                0x00AE344FBAAD8D5E },
            { "std___Func_impl_no_alloc__lambda_008fde1d84668ef9c1f829d801649a3a__void_BSPlatform__BNetResult_unsigned__int64_",
                &RE::RTTI::std___Func_impl_no_alloc__lambda_008fde1d84668ef9c1f829d801649a3a__void_BSPlatform__BNetResult_unsigned__int64_,
                1,
                true,
                false,
                0x89AC079B347D8678,
                0x89AC079B347D8678 },
            { "std___Func_impl_no_alloc__lambda_011e18ed6303dee988fa3bd3cbcd3f6c__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_"
              "BSTArrayHeapAllocator_const_",
                &RE::RTTI::
                    std___Func_impl_no_alloc__lambda_011e18ed6303dee988fa3bd3cbcd3f6c__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_,
                1,
                true,
                false,
                0x8A43EC70E201BF1A,
                0x8A43EC70E201BF1A },
            { "std___Func_impl_no_alloc__lambda_036154eed72d9c42e5223ffe217c5027__void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSUserContentconst_",
                &RE::RTTI::std___Func_impl_no_alloc__lambda_036154eed72d9c42e5223ffe217c5027__void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSUserContentconst_,
                1,
                true,
                false,
                0xA7409707B87AD14F,
                0xA7409707B87AD14F },
            { "std___Func_impl_no_alloc__lambda_04bc9a1c79420d36ffe38d26cfb5a23d__void_BSPlatform__BNetResult_unsigned__int64_",
                &RE::RTTI::std___Func_impl_no_alloc__lambda_04bc9a1c79420d36ffe38d26cfb5a23d__void_BSPlatform__BNetResult_unsigned__int64_,
                1,
                true,
                false,
                0x2ADC3DF12CA3D884,
                0x2ADC3DF12CA3D884 },
            { "std___Func_impl_no_alloc__lambda_04f36db2968287a0c0d9e7d195a436aa__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_"
              "BSTArrayHeapAllocator_const_",
                &RE::RTTI::
                    std___Func_impl_no_alloc__lambda_04f36db2968287a0c0d9e7d195a436aa__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_,
                1,
                true,
                false,
                0x274BF37831213C6A,
                0x274BF37831213C6A },
            { "std___Func_impl_no_alloc__lambda_06ccc8604b61f2cd09364280ed33d423__void_BSPlatform__BNetResult_unsigned__int64_",
                &RE::RTTI::std___Func_impl_no_alloc__lambda_06ccc8604b61f2cd09364280ed33d423__void_BSPlatform__BNetResult_unsigned__int64_,
                1,
                true,
                false,
                0xCDF504E3D7559255,
                0x296196FC8E1CD1E1 },
            { "std___Func_impl_no_alloc__lambda_083c30257708d30f3b4e892262822c5d__void_BSPlatform__BNetResult_unsigned__int64_",
                &RE::RTTI::std___Func_impl_no_alloc__lambda_083c30257708d30f3b4e892262822c5d__void_BSPlatform__BNetResult_unsigned__int64_,
                1,
                true,
                false,
                0x4C402612071CC4EE,
                0x4C402612071CC4EE },
            { "std___Func_impl_no_alloc__lambda_0a603243aa86bc7d99aec086fc12477d__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_"
              "BSTArrayHeapAllocator_const_",
                &RE::RTTI::
                    std___Func_impl_no_alloc__lambda_0a603243aa86bc7d99aec086fc12477d__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_,
                1,
                true,
                false,
                0xC02AB9DB6A5A56C9,
                0xC02AB9DB6A5A56C9 },
            { "std___Func_impl_no_alloc__lambda_0c648407e70a9229a1b3ce9d97bcca04__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_"
              "BSTArrayHeapAllocator_const_",
                &RE::RTTI::
                    std___Func_impl_no_alloc__lambda_0c648407e70a9229a1b3ce9d97bcca04__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_,
                1,
                true,
                false,
                0xC0CFB8FA6180F4CB,
                0xC0CFB8FA6180F4CB },
            { "std___Func_impl_no_alloc__lambda_0cc9652def244a4093a71591aa9120e1__void_BSPlatform__BNetResult_unsigned__int64_",
                &RE::RTTI::std___Func_impl_no_alloc__lambda_0cc9652def244a4093a71591aa9120e1__void_BSPlatform__BNetResult_unsigned__int64_,
                1,
                true,
                false,
                0x61EBAA53A5556592,
                0x61EBAA53A5556592 },
            { "std___Func_impl_no_alloc__lambda_0d571499518f8715e82f53b46306a92d__void_BSPlatform__BNetResult_unsigned__int64_",
                &RE::RTTI::std___Func_impl_no_alloc__lambda_0d571499518f8715e82f53b46306a92d__void_BSPlatform__BNetResult_unsigned__int64_,
                1,
                true,
                false,
                0x220015ACCB665880,
                0x220015ACCB665880 },
            { "std___Func_impl_no_alloc__lambda_0d647bc13e26d9419e3ed1db221128fc__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_"
              "BSTArrayHeapAllocator_const_",
                &RE::RTTI::
                    std___Func_impl_no_alloc__lambda_0d647bc13e26d9419e3ed1db221128fc__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_,
                1,
                true,
                false,
                0x59438F4F6E904F2E,
                0x59438F4F6E904F2E },
            { "std___Func_impl_no_alloc__lambda_0e231cd8cf900bd09dcd943935073dd3__void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSContentId_",
                &RE::RTTI::std___Func_impl_no_alloc__lambda_0e231cd8cf900bd09dcd943935073dd3__void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSContentId_,
                1,
                true,
                false,
                0x4475D366858ECE88,
                0x4475D366858ECE88 },
            { "std___Func_impl_no_alloc__lambda_144ffffc8e14915638c4e049017fbe02__void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSUserContentconst_",
                &RE::RTTI::std___Func_impl_no_alloc__lambda_144ffffc8e14915638c4e049017fbe02__void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSUserContentconst_,
                1,
                true,
                false,
                0x1EC8982C4D7AA82C,
                0x1EC8982C4D7AA82C },
            { "std___Func_impl_no_alloc__lambda_2282775779d2ceb8aa2957183e4abdd3__void_BSPlatform__BNetResult_unsigned__int64_charconst_",
                &RE::RTTI::std___Func_impl_no_alloc__lambda_2282775779d2ceb8aa2957183e4abdd3__void_BSPlatform__BNetResult_unsigned__int64_charconst_,
                1,
                true,
                false,
                0xECDE1132D2A32095,
                0xECDE1132D2A32095 },
            { "std___Func_impl_no_alloc__lambda_22f0981d1513a8d820276f9cffe90da2__void_",
                &RE::RTTI::std___Func_impl_no_alloc__lambda_22f0981d1513a8d820276f9cffe90da2__void_,
                1,
                true,
                false,
                0xAFAEBDCDB7E9DD2C,
                0xAFAEBDCDB7E9DD2C },
            { "std___Func_impl_no_alloc__lambda_23d324676b0d8e2ba7635d310c5354c1__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_"
              "BSTArrayHeapAllocator_const_",
                &RE::RTTI::
                    std___Func_impl_no_alloc__lambda_23d324676b0d8e2ba7635d310c5354c1__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_,
                1,
                true,
                false,
                0x2E2AC2895CB88DED,
                0x2E2AC2895CB88DED },
            { "std___Func_impl_no_alloc__lambda_24101325cc54bf1cb4d42a0539f4477f__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContentCollection_"
              "BSTArrayHeapAllocator_const_",
                &RE::RTTI::
                    std___Func_impl_no_alloc__lambda_24101325cc54bf1cb4d42a0539f4477f__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContentCollection_BSTArrayHeapAllocator_const_,
                1,
                true,
                false,
                0x4E052678DCA2557A,
                0x4E052678DCA2557A },
            { "std___Func_impl_no_alloc__lambda_251388fb3230f29c41fffc8873556525__void_BSPlatform__BNetResult_unsigned__int64_",
                &RE::RTTI::std___Func_impl_no_alloc__lambda_251388fb3230f29c41fffc8873556525__void_BSPlatform__BNetResult_unsigned__int64_,
                1,
                true,
                false,
                0x6B31D523994268D7,
                0x6B31D523994268D7 },
            { "std___Func_impl_no_alloc__lambda_26a0191fef85414916d1091214d41a12__void_BSPlatform__BNetResult_unsigned__int64_",
                &RE::RTTI::std___Func_impl_no_alloc__lambda_26a0191fef85414916d1091214d41a12__void_BSPlatform__BNetResult_unsigned__int64_,
                1,
                true,
                false,
                0x42D6C871431C7E52,
                0x42D6C871431C7E52 },
            { "std___Func_impl_no_alloc__lambda_2fb3c22ae0ee0fad541140d4c38cbdaa__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_"
              "BSTArrayHeapAllocator_const_",
                &RE::RTTI::
                    std___Func_impl_no_alloc__lambda_2fb3c22ae0ee0fad541140d4c38cbdaa__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_,
                1,
                true,
                false,
                0xAFC01516131BC436,
                0xAFC01516131BC436 },
            { "std___Func_impl_no_alloc__lambda_31775e06b920ad1b582539d24ced1364__void_BSPlatform__BNetResult_std__shared_ptr_unsignedchar__",
                &RE::RTTI::std___Func_impl_no_alloc__lambda_31775e06b920ad1b582539d24ced1364__void_BSPlatform__BNetResult_std__shared_ptr_unsignedchar__,
                1,
                true,
                false,
                0xC2A23156A1573B32,
                0xC2A23156A1573B32 },
            { "std___Func_impl_no_alloc__lambda_341b1c9d0e86cae838e573fdd1bf7c90__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_"
              "BSTArrayHeapAllocator_const_",
                &RE::RTTI::
                    std___Func_impl_no_alloc__lambda_341b1c9d0e86cae838e573fdd1bf7c90__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_,
                1,
                true,
                false,
                0x9DA3A981DE6D1587,
                0x9DA3A981DE6D1587 },
            { "std___Func_impl_no_alloc__lambda_356e13d31b5385eb982268ef318f9b2c__void_BSPlatform__BNetResult_unsigned__int64_",
                &RE::RTTI::std___Func_impl_no_alloc__lambda_356e13d31b5385eb982268ef318f9b2c__void_BSPlatform__BNetResult_unsigned__int64_,
                1,
                true,
                false,
                0x359C1EFD31388001,
                0x359C1EFD31388001 },
            { "std___Func_impl_no_alloc__lambda_3f72cc610160381ccdd158818d8dba86__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_"
              "BSTArrayHeapAllocator_const_",
                &RE::RTTI::
                    std___Func_impl_no_alloc__lambda_3f72cc610160381ccdd158818d8dba86__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_,
                1,
                true,
                false,
                0x8A1013FB7A2204D7,
                0x8A1013FB7A2204D7 },
            { "std___Func_impl_no_alloc__lambda_4184050498090430133fbc8cba7aea38__void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSUserContentconst_",
                &RE::RTTI::std___Func_impl_no_alloc__lambda_4184050498090430133fbc8cba7aea38__void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSUserContentconst_,
                1,
                true,
                false,
                0xFBDF28544C6E26A2,
                0xFBDF28544C6E26A2 },
            { "std___Func_impl_no_alloc__lambda_48f7f62bb71b9cf635717813a4b7f9af__void_BSPlatform__BNetResult_unsigned__int64_",
                &RE::RTTI::std___Func_impl_no_alloc__lambda_48f7f62bb71b9cf635717813a4b7f9af__void_BSPlatform__BNetResult_unsigned__int64_,
                1,
                true,
                false,
                0x088F691BD2BDC97A,
                0x088F691BD2BDC97A },
            { "std___Func_impl_no_alloc__lambda_49b3d363b60e5f92a362641f164455c3__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__ContentIdResolution_"
              "BSTArrayHeapAllocator_const_",
                &RE::RTTI::
                    std___Func_impl_no_alloc__lambda_49b3d363b60e5f92a362641f164455c3__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__ContentIdResolution_BSTArrayHeapAllocator_const_,
                1,
                true,
                false,
                0x6C35899580A037DA,
                0x6C35899580A037DA },
            { "std___Func_impl_no_alloc__lambda_4b7cf2aed8fefcef307916bb669dedaf__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_"
              "BSTArrayHeapAllocator_const_",
                &RE::RTTI::
                    std___Func_impl_no_alloc__lambda_4b7cf2aed8fefcef307916bb669dedaf__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_,
                1,
                true,
                false,
                0x631701003B21958B,
                0x631701003B21958B },
            { "std___Func_impl_no_alloc__lambda_4f8c87c30cb7e2da6aa980a61d31bbcb__void_BSPlatform__BNetResult_unsigned__int64_",
                &RE::RTTI::std___Func_impl_no_alloc__lambda_4f8c87c30cb7e2da6aa980a61d31bbcb__void_BSPlatform__BNetResult_unsigned__int64_,
                1,
                true,
                false,
                0xF63D48CA3123C468,
                0xF63D48CA3123C468 },
            { "std___Func_impl_no_alloc__lambda_557b40f586b94fbf09a5bf079a199c6b__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_"
              "BSTArrayHeapAllocator_const_",
                &RE::RTTI::
                    std___Func_impl_no_alloc__lambda_557b40f586b94fbf09a5bf079a199c6b__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_,
                1,
                true,
                false,
                0x21B8C59F9385467A,
                0x21B8C59F9385467A },
            { "std___Func_impl_no_alloc__lambda_558dbc05176e681898996975ea8f068c__void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSUserContentconst_",
                &RE::RTTI::std___Func_impl_no_alloc__lambda_558dbc05176e681898996975ea8f068c__void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSUserContentconst_,
                1,
                true,
                false,
                0xAAB53B82ED6E608B,
                0xAAB53B82ED6E608B },
            { "std___Func_impl_no_alloc__lambda_5745a6f5aa7c37155a76c02c085037fc__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_"
              "BSTArrayHeapAllocator_const_",
                &RE::RTTI::
                    std___Func_impl_no_alloc__lambda_5745a6f5aa7c37155a76c02c085037fc__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_,
                1,
                true,
                false,
                0x4E418A1C73A78531,
                0x4E418A1C73A78531 },
            { "std___Func_impl_no_alloc__lambda_589b696ed2fa73e07b860838e0f4d99b__void_bps__client__BIEventClient__BulkEventsResult_",
                &RE::RTTI::std___Func_impl_no_alloc__lambda_589b696ed2fa73e07b860838e0f4d99b__void_bps__client__BIEventClient__BulkEventsResult_,
                1,
                true,
                false,
                0xDB6FC6B403A57FA2,
                0xDB6FC6B403A57FA2 },
            { "std___Func_impl_no_alloc__lambda_5a67fc8c4a3697b97361d7f4604dcefc__void_BSPlatform__BNetResult_unsigned__int64_",
                &RE::RTTI::std___Func_impl_no_alloc__lambda_5a67fc8c4a3697b97361d7f4604dcefc__void_BSPlatform__BNetResult_unsigned__int64_,
                1,
                true,
                false,
                0x53EAC35152361FC5,
                0x53EAC35152361FC5 },
            { "std___Func_impl_no_alloc__lambda_5a6d5e684335a9749d3ac5587cc8a2fd__void_BSPlatform__BNetResult_unsigned__int64_",
                &RE::RTTI::std___Func_impl_no_alloc__lambda_5a6d5e684335a9749d3ac5587cc8a2fd__void_BSPlatform__BNetResult_unsigned__int64_,
                1,
                true,
                false,
                0x5821FD173A75978A,
                0x5821FD173A75978A },
            { "std___Func_impl_no_alloc__lambda_5ac578ce8ceba394a085771ae82195a7__void_BSPlatform__BNetResult_unsigned__int64_",
                &RE::RTTI::std___Func_impl_no_alloc__lambda_5ac578ce8ceba394a085771ae82195a7__void_BSPlatform__BNetResult_unsigned__int64_,
                1,
                true,
                false,
                0x8EDB8B3FCA221BA8,
                0x6695FD0ED9DDF5AD },
            { "std___Func_impl_no_alloc__lambda_5bf28152be4cdf3664be1ebf94acd6a9__void_BSPlatform__BNetResult_std__shared_ptr_unsignedchar__",
                &RE::RTTI::std___Func_impl_no_alloc__lambda_5bf28152be4cdf3664be1ebf94acd6a9__void_BSPlatform__BNetResult_std__shared_ptr_unsignedchar__,
                1,
                true,
                false,
                0xC58412243D57B775,
                0xC58412243D57B775 },
            { "std___Func_impl_no_alloc__lambda_656b621cf6ae8cbbc1a7618a10febb60__void_BSPlatform__BNetResult_unsigned__int64_",
                &RE::RTTI::std___Func_impl_no_alloc__lambda_656b621cf6ae8cbbc1a7618a10febb60__void_BSPlatform__BNetResult_unsigned__int64_,
                1,
                true,
                false,
                0x3CE707306174DFE4,
                0xCF48799D24CB5810 },
            { "std___Func_impl_no_alloc__lambda_6a0c3a393c69013088aad0e7095ccab0__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__ContentIdResolution_"
              "BSTArrayHeapAllocator_const_",
                &RE::RTTI::
                    std___Func_impl_no_alloc__lambda_6a0c3a393c69013088aad0e7095ccab0__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__ContentIdResolution_BSTArrayHeapAllocator_const_,
                1,
                true,
                false,
                0xF35567B64EE9B6A7,
                0xF35567B64EE9B6A7 },
            { "std___Func_impl_no_alloc__lambda_6ac90b518bffa21d659a446523df54bd__void_BSPlatform__BNetResult_unsigned__int64_",
                &RE::RTTI::std___Func_impl_no_alloc__lambda_6ac90b518bffa21d659a446523df54bd__void_BSPlatform__BNetResult_unsigned__int64_,
                1,
                true,
                false,
                0x13EAC6B080033BD1,
                0x13EAC6B080033BD1 },
            { "std___Func_impl_no_alloc__lambda_74d989c5e6c5291c3c2a6d515570cb1b__void_BSPlatform__BNetResult_unsigned__int64_",
                &RE::RTTI::std___Func_impl_no_alloc__lambda_74d989c5e6c5291c3c2a6d515570cb1b__void_BSPlatform__BNetResult_unsigned__int64_,
                1,
                true,
                false,
                0x4BB5E2550EDBC131,
                0x4BB5E2550EDBC131 },
            { "std___Func_impl_no_alloc__lambda_79b7d5fdb0dd2e4d2d9bae064ef3c72a__void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSUserContentCollectionconst_",
                &RE::RTTI::std___Func_impl_no_alloc__lambda_79b7d5fdb0dd2e4d2d9bae064ef3c72a__void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSUserContentCollectionconst_,
                1,
                true,
                false,
                0xE8E29A65E6672385,
                0xE8E29A65E6672385 },
            { "std___Func_impl_no_alloc__lambda_830e43bc1c5da115f8fd2b8b993d5848__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_"
              "BSTArrayHeapAllocator_const_",
                &RE::RTTI::
                    std___Func_impl_no_alloc__lambda_830e43bc1c5da115f8fd2b8b993d5848__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_,
                1,
                true,
                false,
                0x89BE4A1EE6DA1A96,
                0x89BE4A1EE6DA1A96 },
            { "std___Func_impl_no_alloc__lambda_85b754086fa1198379c27d253847d508__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_"
              "BSTArrayHeapAllocator_const_",
                &RE::RTTI::
                    std___Func_impl_no_alloc__lambda_85b754086fa1198379c27d253847d508__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_,
                1,
                true,
                false,
                0xD4B7CCDEE6BAA59D,
                0xD4B7CCDEE6BAA59D },
            { "std___Func_impl_no_alloc__lambda_8605220698b359760e63c3af1e046120__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_"
              "BSTArrayHeapAllocator_const_",
                &RE::RTTI::
                    std___Func_impl_no_alloc__lambda_8605220698b359760e63c3af1e046120__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_,
                1,
                true,
                false,
                0x6A1E98DDF5EA9C81,
                0x6A1E98DDF5EA9C81 },
            { "std___Func_impl_no_alloc__lambda_898c6c168e279f373b2c8ce5205111b5__void_BSPlatform__BNetResult_unsigned__int64_",
                &RE::RTTI::std___Func_impl_no_alloc__lambda_898c6c168e279f373b2c8ce5205111b5__void_BSPlatform__BNetResult_unsigned__int64_,
                1,
                true,
                false,
                0xF355DCC93DCED711,
                0xF355DCC93DCED711 },
            { "std___Func_impl_no_alloc__lambda_97bc35a1ba2ee23c2af7169581b29e77__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_"
              "BSTArrayHeapAllocator_const_",
                &RE::RTTI::
                    std___Func_impl_no_alloc__lambda_97bc35a1ba2ee23c2af7169581b29e77__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_,
                1,
                true,
                false,
                0xEA3FE26EE487C58F,
                0xEA3FE26EE487C58F },
            { "std___Func_impl_no_alloc__lambda_983460786c90069a37842147b2ff4c60__void_BSPlatform__BNetResult_unsigned__int64_charconst_",
                &RE::RTTI::std___Func_impl_no_alloc__lambda_983460786c90069a37842147b2ff4c60__void_BSPlatform__BNetResult_unsigned__int64_charconst_,
                1,
                true,
                false,
                0x7BB11D6B3035D4D7,
                0x7BB11D6B3035D4D7 },
            { "std___Func_impl_no_alloc__lambda_9c9513acee83105d52dafa92ec70d9fe__void_BSPlatform__BNetResult_unsigned__int64_int_",
                &RE::RTTI::std___Func_impl_no_alloc__lambda_9c9513acee83105d52dafa92ec70d9fe__void_BSPlatform__BNetResult_unsigned__int64_int_,
                1,
                true,
                false,
                0x4022045137EE436A,
                0xBABBE37BE8A3BB1E },
            { "std___Func_impl_no_alloc__lambda_a1ccfda597b38fb51a8b95f820d79bbc__void_void_",
                &RE::RTTI::std___Func_impl_no_alloc__lambda_a1ccfda597b38fb51a8b95f820d79bbc__void_void_,
                1,
                true,
                false,
                0xCD7381CD134B13B4,
                0xCD7381CD134B13B4 },
            { "std___Func_impl_no_alloc__lambda_a7a558bcbf84466d538f532fa9386187__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_"
              "BSTArrayHeapAllocator_const_",
                &RE::RTTI::
                    std___Func_impl_no_alloc__lambda_a7a558bcbf84466d538f532fa9386187__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_,
                1,
                true,
                false,
                0xB11EED6E750FEAEE,
                0xB11EED6E750FEAEE },
            { "std___Func_impl_no_alloc__lambda_a7b519e40e2a05bcf6ef35a61fc14e64__void_bool_",
                &RE::RTTI::std___Func_impl_no_alloc__lambda_a7b519e40e2a05bcf6ef35a61fc14e64__void_bool_,
                1,
                true,
                false,
                0x39BD75A116E5C602,
                0x39BD75A116E5C602 },
            { "std___Func_impl_no_alloc__lambda_ab5efb8906332359f1bf97b10215fa1d__void_bps__client__BIEventClient__BulkEventsResult_",
                &RE::RTTI::std___Func_impl_no_alloc__lambda_ab5efb8906332359f1bf97b10215fa1d__void_bps__client__BIEventClient__BulkEventsResult_,
                1,
                true,
                false,
                0x450FBDBCF8ACC63C,
                0x450FBDBCF8ACC63C },
            { "std___Func_impl_no_alloc__lambda_b2ed23b10d46bbc149572a2e7226f03f__void_BSPlatform__BNetResult_unsigned__int64_",
                &RE::RTTI::std___Func_impl_no_alloc__lambda_b2ed23b10d46bbc149572a2e7226f03f__void_BSPlatform__BNetResult_unsigned__int64_,
                1,
                true,
                false,
                0xB903C65C0F91876A,
                0xB903C65C0F91876A },
            { "std___Func_impl_no_alloc__lambda_b4c5b0b43adc9175cc4e5b0308e10dbd__void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSExternalServerStatusInfoconst_",
                &RE::RTTI::
                    std___Func_impl_no_alloc__lambda_b4c5b0b43adc9175cc4e5b0308e10dbd__void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSExternalServerStatusInfoconst_,
                1,
                true,
                false,
                0x79FC25D867A94E07,
                0x79FC25D867A94E07 },
            { "std___Func_impl_no_alloc__lambda_bd4587c5bcdedc284e65124eb2a89b37__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_"
              "BSTArrayHeapAllocator_const_",
                &RE::RTTI::
                    std___Func_impl_no_alloc__lambda_bd4587c5bcdedc284e65124eb2a89b37__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_,
                1,
                true,
                false,
                0x3D71E043848D2358,
                0x3D71E043848D2358 },
            { "std___Func_impl_no_alloc__lambda_bdc90a1f2ded0bb10cb0ca84e1e02309__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_"
              "BSTArrayHeapAllocator_const_",
                &RE::RTTI::
                    std___Func_impl_no_alloc__lambda_bdc90a1f2ded0bb10cb0ca84e1e02309__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_,
                1,
                true,
                false,
                0x2C3135DCD41C97AD,
                0x2C3135DCD41C97AD },
            { "std___Func_impl_no_alloc__lambda_bf6fca9bd34847c8454f6faee1131438__void_",
                &RE::RTTI::std___Func_impl_no_alloc__lambda_bf6fca9bd34847c8454f6faee1131438__void_,
                1,
                true,
                false,
                0x00DA8E3E1C95CCCA,
                0x00DA8E3E1C95CCCA },
            { "std___Func_impl_no_alloc__lambda_bfb1ab4e1b67fe4917494ce948904dda__void_BSPlatform__BNetResult_unsigned__int64_",
                &RE::RTTI::std___Func_impl_no_alloc__lambda_bfb1ab4e1b67fe4917494ce948904dda__void_BSPlatform__BNetResult_unsigned__int64_,
                1,
                true,
                false,
                0xC213D57B4EBF3F29,
                0xC213D57B4EBF3F29 },
            { "std___Func_impl_no_alloc__lambda_c4992977bc83d23dd7ddc83777ebf0f9__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_"
              "BSTArrayHeapAllocator_const_",
                &RE::RTTI::
                    std___Func_impl_no_alloc__lambda_c4992977bc83d23dd7ddc83777ebf0f9__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_,
                1,
                true,
                false,
                0x0706065B2653DCE6,
                0x0706065B2653DCE6 },
            { "std___Func_impl_no_alloc__lambda_ca385279841a02d7bffb4b6fcea423c0__void_BSPlatform__BNetResult_unsigned__int64_",
                &RE::RTTI::std___Func_impl_no_alloc__lambda_ca385279841a02d7bffb4b6fcea423c0__void_BSPlatform__BNetResult_unsigned__int64_,
                1,
                true,
                false,
                0x1A5A20F256E69114,
                0x1A5A20F256E69114 },
            { "std___Func_impl_no_alloc__lambda_ccdee52e23905567280fdb6afe3f9ae6__void_BSPlatform__BNetResult_unsigned__int64_",
                &RE::RTTI::std___Func_impl_no_alloc__lambda_ccdee52e23905567280fdb6afe3f9ae6__void_BSPlatform__BNetResult_unsigned__int64_,
                1,
                true,
                false,
                0x0DBC1EEB7A39E96B,
                0x0DBC1EEB7A39E96B },
            { "std___Func_impl_no_alloc__lambda_d07cb6c2f5ce4c327a90d2b0288f0754__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_"
              "BSTArrayHeapAllocator_const_",
                &RE::RTTI::
                    std___Func_impl_no_alloc__lambda_d07cb6c2f5ce4c327a90d2b0288f0754__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_,
                1,
                true,
                false,
                0xE5367A58072F101E,
                0xE5367A58072F101E },
            { "std___Func_impl_no_alloc__lambda_d2c774bcda7859add07b8ed7e6680145__void_BSPlatform__BNetResult_unsigned__int64_",
                &RE::RTTI::std___Func_impl_no_alloc__lambda_d2c774bcda7859add07b8ed7e6680145__void_BSPlatform__BNetResult_unsigned__int64_,
                1,
                true,
                false,
                0x99E6D3A876DEB42D,
                0x99E6D3A876DEB42D },
            { "std___Func_impl_no_alloc__lambda_d72033449d9173136745a0e5ecb5b47c__void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSUserContentconst_", &RE::RTTI::std___Func_impl_no_alloc__lambda_d72033449d9173136745a0e5ecb5b47c__void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSUserContentconst_, 1, true, false, 0x8ADC7AED95CFCA0A, 0x8ADC7AED95CFCA0A },
            { "std___Func_impl_no_alloc__lambda_d7cc8a6cdaf1b55bd6617ea9734c8fc7__void_",
                &RE::RTTI::std___Func_impl_no_alloc__lambda_d7cc8a6cdaf1b55bd6617ea9734c8fc7__void_,
                1,
                true,
                false,
                0x49A3061D03CABEA0,
                0xC69BBAE4C38B609F },
            { "std___Func_impl_no_alloc__lambda_d9e02414e44a94b65e1e25b47f6a7105__void_BSPlatform__BNetResult_unsigned__int64_",
                &RE::RTTI::std___Func_impl_no_alloc__lambda_d9e02414e44a94b65e1e25b47f6a7105__void_BSPlatform__BNetResult_unsigned__int64_,
                1,
                true,
                false,
                0x948C6A17B91059F4,
                0x9B25284786842EB4 },
            { "std___Func_impl_no_alloc__lambda_dcc72c94beace030fae718713f8d3938__void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSUserContentconst_",
                &RE::RTTI::std___Func_impl_no_alloc__lambda_dcc72c94beace030fae718713f8d3938__void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSUserContentconst_,
                1,
                true,
                false,
                0x15EB89910D1A89C8,
                0x15EB89910D1A89C8 },
            { "std___Func_impl_no_alloc__lambda_e646e131293167726b75a58790a76ead__void_bps__client__BIEventClient__CreateSessionResult_",
                &RE::RTTI::std___Func_impl_no_alloc__lambda_e646e131293167726b75a58790a76ead__void_bps__client__BIEventClient__CreateSessionResult_,
                1,
                true,
                false,
                0xB460D72BA582D1AC,
                0xB460D72BA582D1AC },
            { "std___Func_impl_no_alloc__lambda_e6c73e78bebc5eef6f32d9f780dca163__void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSUserContentconst_",
                &RE::RTTI::std___Func_impl_no_alloc__lambda_e6c73e78bebc5eef6f32d9f780dca163__void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSUserContentconst_,
                1,
                true,
                false,
                0xEF89014A7D7E7B1C,
                0xEF89014A7D7E7B1C },
            { "std___Func_impl_no_alloc__lambda_eb57f6243b870ea53db33c15a455940e__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_"
              "BSTArrayHeapAllocator_const_",
                &RE::RTTI::
                    std___Func_impl_no_alloc__lambda_eb57f6243b870ea53db33c15a455940e__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_,
                1,
                true,
                false,
                0xE719C24944360858,
                0xE719C24944360858 },
            { "std___Func_impl_no_alloc__lambda_ed12f3f97c740fc4efe6fbad43373cdf__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_"
              "BSTArrayHeapAllocator_const_",
                &RE::RTTI::
                    std___Func_impl_no_alloc__lambda_ed12f3f97c740fc4efe6fbad43373cdf__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_,
                1,
                true,
                false,
                0x5866FBDED83B5CED,
                0x5866FBDED83B5CED },
            { "std___Func_impl_no_alloc__lambda_f0df72efa3b74284f064342daac2cf7c__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_"
              "BSTArrayHeapAllocator_const_",
                &RE::RTTI::
                    std___Func_impl_no_alloc__lambda_f0df72efa3b74284f064342daac2cf7c__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_,
                1,
                true,
                false,
                0xDE281C74DF0BDBD5,
                0xDE281C74DF0BDBD5 },
            { "std___Func_impl_no_alloc__lambda_f2a8230235878cd03857530120e35eb2__void_BSPlatform__BNetResult_unsigned__int64_",
                &RE::RTTI::std___Func_impl_no_alloc__lambda_f2a8230235878cd03857530120e35eb2__void_BSPlatform__BNetResult_unsigned__int64_,
                1,
                true,
                false,
                0x22E16E71997FDFE6,
                0x22E16E71997FDFE6 },
            { "std___Func_impl_no_alloc__lambda_f3458bcf960f29d5e9af3c96a2edac0e__void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSUserContentconst_",
                &RE::RTTI::std___Func_impl_no_alloc__lambda_f3458bcf960f29d5e9af3c96a2edac0e__void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSUserContentconst_,
                1,
                true,
                false,
                0xC215990B826F858B,
                0xC215990B826F858B },
            { "std___Func_impl_no_alloc__lambda_f67d2e4b9f179e0a530f70aea2df6d2f__void_bool_",
                &RE::RTTI::std___Func_impl_no_alloc__lambda_f67d2e4b9f179e0a530f70aea2df6d2f__void_bool_,
                1,
                true,
                false,
                0xCBB52F50385CF1CE,
                0xCBB52F50385CF1CE },
            { "std___Func_impl_no_alloc__lambda_f9fed838dd5c57d1ab73ed7dfab6f2b4__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_"
              "BSTArrayHeapAllocator_const_",
                &RE::RTTI::
                    std___Func_impl_no_alloc__lambda_f9fed838dd5c57d1ab73ed7dfab6f2b4__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_,
                1,
                true,
                false,
                0x3E1DBB36742A74E7,
                0x3E1DBB36742A74E7 },
            { "std___Func_impl_no_alloc__lambda_ff26ef2c8de59f0e95bcb7d77631d366__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_"
              "BSTArrayHeapAllocator_const_",
                &RE::RTTI::
                    std___Func_impl_no_alloc__lambda_ff26ef2c8de59f0e95bcb7d77631d366__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_,
                1,
                true,
                false,
                0xB825F7FC099CE6E8,
                0xB825F7FC099CE6E8 },
            { "std___Func_impl_no_alloc_bool___TextureCreator__createTask__bool_TextureCreator__createTask_",
                &RE::RTTI::std___Func_impl_no_alloc_bool___TextureCreator__createTask__bool_TextureCreator__createTask_,
                1,
                true,
                false,
                0xF240D0CF35FB3109,
                0xF240D0CF35FB3109 },
            { "std___Func_impl_no_alloc_std___Binder_std___Unforced_bool_SearchPage____void__SearchPage__void_",
                &RE::RTTI::std___Func_impl_no_alloc_std___Binder_std___Unforced_bool_SearchPage____void__SearchPage__void_,
                1,
                true,
                false,
                0x5EC027C30FEC22D1,
                0x5EC027C30FEC22D1 },
            { "std___Func_impl_no_alloc_std___Binder_std___Unforced_void_DownloadProgressBar____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__"
              "MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__DownloadProgressBar_std___Ph_1_const_"
              "std___Ph_2_const_std___Ph_3_const__void_MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_"
              "MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT_",
                &RE::RTTI::
                    std___Func_impl_no_alloc_std___Binder_std___Unforced_void_DownloadProgressBar____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__DownloadProgressBar_std___Ph_1_const_std___Ph_2_const_std___Ph_3_const__void_MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT_,
                1,
                true,
                false,
                0x5E125B5257BA9981,
                0x5E125B5257BA9981 },
            { "std___Func_impl_no_alloc_std___Binder_std___Unforced_void_DownloadingPopUp____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__"
              "MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__DownloadingPopUp_std___Ph_1_const_"
              "std___Ph_2_const_std___Ph_3_const__void_MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_"
              "MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT_",
                &RE::RTTI::
                    std___Func_impl_no_alloc_std___Binder_std___Unforced_void_DownloadingPopUp____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__DownloadingPopUp_std___Ph_1_const_std___Ph_2_const_std___Ph_3_const__void_MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT_,
                1,
                true,
                false,
                0xB431A82D0B501C4B,
                0xB431A82D0B501C4B },
            { "std___Func_impl_no_alloc_std___Binder_std___Unforced_void_FilterSideBar____void__FilterSideBar__void_",
                &RE::RTTI::std___Func_impl_no_alloc_std___Binder_std___Unforced_void_FilterSideBar____void__FilterSideBar__void_,
                1,
                true,
                false,
                0x575F8AF9EF212A25,
                0x575F8AF9EF212A25 },
            { "std___Func_impl_no_alloc_std___Binder_std___Unforced_void_LoadOrderArchive____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__"
              "MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__LoadOrderArchive_std___Ph_1_const_"
              "std___Ph_2_const_std___Ph_3_const__void_MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_"
              "MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT_",
                &RE::RTTI::
                    std___Func_impl_no_alloc_std___Binder_std___Unforced_void_LoadOrderArchive____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__LoadOrderArchive_std___Ph_1_const_std___Ph_2_const_std___Ph_3_const__void_MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT_,
                1,
                true,
                false,
                0xCF4B2DB6D0FBEE6F,
                0xCF4B2DB6D0FBEE6F },
            { "std___Func_impl_no_alloc_std___Binder_std___Unforced_void_LoadOrderArchive____void__LoadOrderArchive__void_",
                &RE::RTTI::std___Func_impl_no_alloc_std___Binder_std___Unforced_void_LoadOrderArchive____void__LoadOrderArchive__void_,
                1,
                true,
                false,
                0xA28868A50B4855B7,
                0xA28868A50B4855B7 },
            { "std___Func_impl_no_alloc_std___Binder_std___Unforced_void_LoadOrderBox____void__LoadOrderBox__void_",
                &RE::RTTI::std___Func_impl_no_alloc_std___Binder_std___Unforced_void_LoadOrderBox____void__LoadOrderBox__void_,
                1,
                true,
                false,
                0xD42001C55461640C,
                0xD42001C55461640C },
            { "std___Func_impl_no_alloc_std___Binder_std___Unforced_void_LoadOrder____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__"
              "MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__LoadOrder_std___Ph_1_const_std___Ph_"
              "2_const_std___Ph_3_const__void_MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__"
              "MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT_",
                &RE::RTTI::
                    std___Func_impl_no_alloc_std___Binder_std___Unforced_void_LoadOrder____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__LoadOrder_std___Ph_1_const_std___Ph_2_const_std___Ph_3_const__void_MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT_,
                1,
                true,
                false,
                0x7EA28F1538A51726,
                0x7EA28F1538A51726 },
            { "std___Func_impl_no_alloc_std___Binder_std___Unforced_void_LoadOrder____void__LoadOrder__void_",
                &RE::RTTI::std___Func_impl_no_alloc_std___Binder_std___Unforced_void_LoadOrder____void__LoadOrder__void_,
                1,
                true,
                false,
                0x03CD62FDC7A92137,
                0x03CD62FDC7A92137 },
            { "std___Func_impl_no_alloc_std___Binder_std___Unforced_void_MissingContent____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__"
              "MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__MissingContent_std___Ph_1_const_std__"
              "_Ph_2_const_std___Ph_3_const__void_MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__"
              "MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT_",
                &RE::RTTI::
                    std___Func_impl_no_alloc_std___Binder_std___Unforced_void_MissingContent____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__MissingContent_std___Ph_1_const_std___Ph_2_const_std___Ph_3_const__void_MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT_,
                1,
                true,
                false,
                0x926BB1D6DE287E46,
                0x926BB1D6DE287E46 },
            { "std___Func_impl_no_alloc_std___Binder_std___Unforced_void_OfflineLoadOrder____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__"
              "MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__OfflineLoadOrder_std___Ph_1_const_"
              "std___Ph_2_const_std___Ph_3_const__void_MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_"
              "MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT_",
                &RE::RTTI::
                    std___Func_impl_no_alloc_std___Binder_std___Unforced_void_OfflineLoadOrder____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__OfflineLoadOrder_std___Ph_1_const_std___Ph_2_const_std___Ph_3_const__void_MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT_,
                1,
                true,
                false,
                0xCE241EDA871DE4D0,
                0xCE241EDA871DE4D0 },
            { "std___Func_impl_no_alloc_std___Binder_std___Unforced_void_OfflineLoadOrder____void__OfflineLoadOrder__void_",
                &RE::RTTI::std___Func_impl_no_alloc_std___Binder_std___Unforced_void_OfflineLoadOrder____void__OfflineLoadOrder__void_,
                1,
                true,
                false,
                0x620155918ED88084,
                0x620155918ED88084 },
            { "std___Func_impl_no_alloc_std___Binder_std___Unforced_void_Options____void__Options__void_",
                &RE::RTTI::std___Func_impl_no_alloc_std___Binder_std___Unforced_void_Options____void__Options__void_,
                1,
                true,
                false,
                0xF329689432DA43F4,
                0xF329689432DA43F4 },
            { "std___Func_impl_no_alloc_std___Binder_std___Unforced_void_SearchPage____void__SearchPage__void_",
                &RE::RTTI::std___Func_impl_no_alloc_std___Binder_std___Unforced_void_SearchPage____void__SearchPage__void_,
                1,
                true,
                false,
                0xF327359AD496C182,
                0xF327359AD496C182 },
            { "std___Func_impl_no_alloc_std___Binder_std___Unforced_void_SearchResultsPage____void__SearchResultsPage__void_",
                &RE::RTTI::std___Func_impl_no_alloc_std___Binder_std___Unforced_void_SearchResultsPage____void__SearchResultsPage__void_,
                1,
                true,
                false,
                0xC0743C1E685358D2,
                0xC0743C1E685358D2 },
            { "std___Func_impl_no_alloc_std___Binder_std___Unforced_void_SideBar____void__SideBar__void_",
                &RE::RTTI::std___Func_impl_no_alloc_std___Binder_std___Unforced_void_SideBar____void__SideBar__void_,
                1,
                true,
                false,
                0x8920A0D8F1FE1203,
                0x8920A0D8F1FE1203 },
            { "std___Func_impl_no_alloc_std___Binder_std___Unforced_void_StorageSpaceBar____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__"
              "MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__StorageSpaceBar_std___Ph_1_const_std_"
              "__Ph_2_const_std___Ph_3_const__void_MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__"
              "MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT_",
                &RE::RTTI::
                    std___Func_impl_no_alloc_std___Binder_std___Unforced_void_StorageSpaceBar____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__StorageSpaceBar_std___Ph_1_const_std___Ph_2_const_std___Ph_3_const__void_MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT_,
                1,
                true,
                false,
                0x6AFC20F8316D3E04,
                0x6AFC20F8316D3E04 },
            { "std___Func_impl_no_alloc_std___Binder_std___Unforced_void_UI_Gallery____void__UI_Gallery__void_",
                &RE::RTTI::std___Func_impl_no_alloc_std___Binder_std___Unforced_void_UI_Gallery____void__UI_Gallery__void_,
                1,
                true,
                false,
                0xEDFDDA09DB2AA462,
                0xEDFDDA09DB2AA462 },
            { "std___Func_impl_no_alloc_std___Binder_std___Unforced_void_UI_Manager____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__"
              "MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__UI_Manager_std___Ph_1_const_std___Ph_"
              "2_const_std___Ph_3_const__void_MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__"
              "MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT_",
                &RE::RTTI::
                    std___Func_impl_no_alloc_std___Binder_std___Unforced_void_UI_Manager____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__UI_Manager_std___Ph_1_const_std___Ph_2_const_std___Ph_3_const__void_MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT_,
                1,
                true,
                false,
                0xF1C7B3F10A4BA910,
                0xF1C7B3F10A4BA910 },
            { "std___Func_impl_no_alloc_std___Binder_std___Unforced_void_UI_Manager____void__UI_Manager__void_",
                &RE::RTTI::std___Func_impl_no_alloc_std___Binder_std___Unforced_void_UI_Manager____void__UI_Manager__void_,
                1,
                true,
                false,
                0x8CB05230F4E78D37,
                0x8CB05230F4E78D37 },
            { "std___Func_impl_no_alloc_std___Binder_std___Unforced_void_UI_ScrollingBannerList____void__UI_ScrollingBannerList__void_",
                &RE::RTTI::std___Func_impl_no_alloc_std___Binder_std___Unforced_void_UI_ScrollingBannerList____void__UI_ScrollingBannerList__void_,
                1,
                true,
                false,
                0x5EE5E1A1AC44732D,
                0x5EE5E1A1AC44732D },
            { "std___Func_impl_no_alloc_std___Binder_std___Unforced_void_UI_ScrollingList____void__UI_ScrollingList__void_",
                &RE::RTTI::std___Func_impl_no_alloc_std___Binder_std___Unforced_void_UI_ScrollingList____void__UI_ScrollingList__void_,
                1,
                true,
                false,
                0xA91C6F244076971F,
                0xA91C6F244076971F },
            { "std___Func_impl_no_alloc_std___Binder_std___Unforced_void_UI_bottomBar____void__UI_bottomBar__void_",
                &RE::RTTI::std___Func_impl_no_alloc_std___Binder_std___Unforced_void_UI_bottomBar____void__UI_bottomBar__void_,
                1,
                true,
                false,
                0x54225E8CD1B8D483,
                0x54225E8CD1B8D483 },
            { "std___Func_impl_no_alloc_std___Binder_std___Unforced_void_UI_detailsPage____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__"
              "MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__UI_detailsPage_std___Ph_1_const_std__"
              "_Ph_2_const_std___Ph_3_const__void_MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__"
              "MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT_",
                &RE::RTTI::std___Func_impl_no_alloc_std___Binder_std___Unforced_void_UI_detailsPage____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__UI_detailsPage_std___Ph_1_const_std___Ph_2_const_std___Ph_3_const__void_MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT_,
                1,
                true,
                false,
                0x778F5B146AF5AE67,
                0x778F5B146AF5AE67 },
            { "std___Func_impl_no_alloc_std___Binder_std___Unforced_void_UI_detailsPage____void__UI_detailsPage__void_",
                &RE::RTTI::std___Func_impl_no_alloc_std___Binder_std___Unforced_void_UI_detailsPage____void__UI_detailsPage__void_,
                1,
                true,
                false,
                0xCCBAC1531E34A065,
                0xCCBAC1531E34A065 },
            { "std___Func_impl_no_alloc_std___Binder_std___Unforced_void_UI_topBar____void__UI_topBar__void_",
                &RE::RTTI::std___Func_impl_no_alloc_std___Binder_std___Unforced_void_UI_topBar____void__UI_topBar__void_,
                1,
                true,
                false,
                0xF51E004BBC7F2750,
                0xF51E004BBC7F2750 },
            { "std___Func_impl_no_alloc_std___Binder_std___Unforced_void_Warning____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_"
              "std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__Warning_std___Ph_1_const_std___Ph_2_const_std___Ph_3_const__"
              "void_MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___"
              "MarketplaceEvent__MARKETPLACE_REQUEST_RESULT_",
                &RE::RTTI::
                    std___Func_impl_no_alloc_std___Binder_std___Unforced_void_Warning____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__Warning_std___Ph_1_const_std___Ph_2_const_std___Ph_3_const__void_MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT_,
                1,
                true,
                false,
                0xFF8ED42A3DD4C723,
                0xFF8ED42A3DD4C723 },
            { "std___Func_impl_no_alloc_void___BSPlatform__BNetResult_unsigned__int64_BSPlatform__BNetStreamStatus_unsignedchar_unsigned__int64__void_BSPlatform__BNetResult_"
              "unsigned__int64_BSPlatform__BNetStreamStatus_unsignedchar_unsigned__int64_",
                &RE::RTTI::
                    std___Func_impl_no_alloc_void___BSPlatform__BNetResult_unsigned__int64_BSPlatform__BNetStreamStatus_unsignedchar_unsigned__int64__void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BNetStreamStatus_unsignedchar_unsigned__int64_,
                1,
                true,
                false,
                0x15C4094080501F74,
                0x15C4094080501F74 },
            { "std___Func_impl_no_alloc_void___BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSUserContentCollectionconst__void_BSPlatform__BNetResult_unsigned__int64_"
              "BSPlatform__BSUserContentCollectionconst_",
                &RE::RTTI::
                    std___Func_impl_no_alloc_void___BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSUserContentCollectionconst__void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSUserContentCollectionconst_,
                1,
                true,
                false,
                0x019F48258826D0A7,
                0x019F48258826D0A7 },
            { "std___Func_impl_no_alloc_void___BSPlatform__BNetResult_unsigned__int64_BSPlatform__Vccs__BundlePreviewInfo__void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__"
              "Vccs__BundlePreviewInfo_",
                &RE::RTTI::
                    std___Func_impl_no_alloc_void___BSPlatform__BNetResult_unsigned__int64_BSPlatform__Vccs__BundlePreviewInfo__void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__Vccs__BundlePreviewInfo_,
                1,
                true,
                false,
                0x09934229504A4201,
                0x09934229504A4201 },
            { "std___Func_impl_no_alloc_void___BSPlatform__BNetResult_unsigned__int64_BSTArray_BSFixedString_BSTArrayHeapAllocator_const__void_BSPlatform__BNetResult_unsigned__"
              "int64_BSTArray_BSFixedString_BSTArrayHeapAllocator_const_",
                &RE::RTTI::
                    std___Func_impl_no_alloc_void___BSPlatform__BNetResult_unsigned__int64_BSTArray_BSFixedString_BSTArrayHeapAllocator_const__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSFixedString_BSTArrayHeapAllocator_const_,
                1,
                true,
                false,
                0x7F93B9FF6710B3E0,
                0x7F93B9FF6710B3E0 },
            { "std___Func_impl_no_alloc_void___BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContentCollection_BSTArrayHeapAllocator_const__void_BSPlatform__"
              "BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContentCollection_BSTArrayHeapAllocator_const_",
                &RE::RTTI::
                    std___Func_impl_no_alloc_void___BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContentCollection_BSTArrayHeapAllocator_const__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContentCollection_BSTArrayHeapAllocator_const_,
                1,
                true,
                false,
                0xA3AD3CF1D752133F,
                0xA3AD3CF1D752133F },
            { "std___Func_impl_no_alloc_void___BSPlatform__BNetResult_unsigned__int64_BSTArray_unsignedint_BSTArrayHeapAllocator_const__void_BSPlatform__BNetResult_unsigned__"
              "int64_BSTArray_unsignedint_BSTArrayHeapAllocator_const_",
                &RE::RTTI::
                    std___Func_impl_no_alloc_void___BSPlatform__BNetResult_unsigned__int64_BSTArray_unsignedint_BSTArrayHeapAllocator_const__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_unsignedint_BSTArrayHeapAllocator_const_,
                1,
                true,
                false,
                0xD119A4CB3905CE91,
                0xD119A4CB3905CE91 },
            { "std___Func_impl_no_alloc_void___BSPlatform__BNetResult_unsigned__int64_charconst_charconst__void_BSPlatform__BNetResult_unsigned__int64_charconst_charconst_",
                &RE::RTTI::
                    std___Func_impl_no_alloc_void___BSPlatform__BNetResult_unsigned__int64_charconst_charconst__void_BSPlatform__BNetResult_unsigned__int64_charconst_charconst_,
                1,
                true,
                false,
                0x1CD485B6DED8F1D2,
                0x1CD485B6DED8F1D2 },
            { "std___Func_impl_no_alloc_void___BSPlatform__BNetResult_unsigned__int64_charconst_std__vector_BSPlatform__BSEntitlementMapping_std__allocator_BSPlatform__"
              "BSEntitlementMapping____void_BSPlatform__BNetResult_unsigned__int64_charconst_std__vector_BSPlatform__BSEntitlementMapping_std__allocator_BSPlatform__"
              "BSEntitlementMapping___",
                &RE::RTTI::
                    std___Func_impl_no_alloc_void___BSPlatform__BNetResult_unsigned__int64_charconst_std__vector_BSPlatform__BSEntitlementMapping_std__allocator_BSPlatform__BSEntitlementMapping____void_BSPlatform__BNetResult_unsigned__int64_charconst_std__vector_BSPlatform__BSEntitlementMapping_std__allocator_BSPlatform__BSEntitlementMapping___,
                1,
                true,
                false,
                0xE493877E83C93B1C,
                0xE493877E83C93B1C },
            { "std___Func_impl_no_alloc_void___BSPlatform__BNetResult_unsigned__int64_std__shared_ptr_void__unsigned__int64__void_BSPlatform__BNetResult_unsigned__int64_std__"
              "shared_ptr_void__unsigned__int64_",
                &RE::RTTI::
                    std___Func_impl_no_alloc_void___BSPlatform__BNetResult_unsigned__int64_std__shared_ptr_void__unsigned__int64__void_BSPlatform__BNetResult_unsigned__int64_std__shared_ptr_void__unsigned__int64_,
                1,
                true,
                false,
                0x7E9A8D6BB09446A1,
                0x7E9A8D6BB09446A1 },
            { "std___Func_impl_no_alloc_void___BSTArray_BSPlatform__BSContentId_BSTArrayHeapAllocator_const__void_BSTArray_BSPlatform__BSContentId_BSTArrayHeapAllocator_const_",
                &RE::RTTI::
                    std___Func_impl_no_alloc_void___BSTArray_BSPlatform__BSContentId_BSTArrayHeapAllocator_const__void_BSTArray_BSPlatform__BSContentId_BSTArrayHeapAllocator_const_,
                1,
                true,
                false,
                0x92FFBD453279E1FA,
                0x92FFBD453279E1FA },
            { "std___Func_impl_no_alloc_void___DownloadAll__DownloadAllResult_BSPlatform__BNetResult_unsignedint__void_DownloadAll__DownloadAllResult_BSPlatform__BNetResult_"
              "unsignedint_",
                &RE::RTTI::
                    std___Func_impl_no_alloc_void___DownloadAll__DownloadAllResult_BSPlatform__BNetResult_unsignedint__void_DownloadAll__DownloadAllResult_BSPlatform__BNetResult_unsignedint_,
                1,
                true,
                false,
                0x991F81E4D13CEA95,
                0x991F81E4D13CEA95 },
            { "std___Func_impl_no_alloc_void___MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__"
              "MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__void_MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__"
              "MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT_",
                &RE::RTTI::
                    std___Func_impl_no_alloc_void___MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__void_MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT_,
                1,
                true,
                false,
                0xBF28732C398CD722,
                0xBF28732C398CD722 },
            { "std___Func_impl_no_alloc_void___Upsell__UpsellResult_bool__void_Upsell__UpsellResult_bool_",
                &RE::RTTI::std___Func_impl_no_alloc_void___Upsell__UpsellResult_bool__void_Upsell__UpsellResult_bool_,
                1,
                true,
                false,
                0x029E36889AF214B6,
                0x029E36889AF214B6 },
            { "std___Func_impl_no_alloc_void___charconst_bool__void_charconst_bool_",
                &RE::RTTI::std___Func_impl_no_alloc_void___charconst_bool__void_charconst_bool_,
                1,
                true,
                false,
                0x352101D729CCC322,
                0x352101D729CCC322 },
            { "std___Func_impl_no_alloc_void___cpr__CurlHolder__void_cpr__CurlHolder_",
                &RE::RTTI::std___Func_impl_no_alloc_void___cpr__CurlHolder__void_cpr__CurlHolder_,
                1,
                true,
                false,
                0x043EED3AFF371930,
                0x043EED3AFF371930 },
            { "std___LaunchPad_std__unique_ptr_std__tuple__lambda_1ee3660224f477add4b6d3886ad28d9c__charconst__std__default_delete_std__tuple__lambda_"
              "1ee3660224f477add4b6d3886ad28d9c__charconst____",
                &RE::RTTI::
                    std___LaunchPad_std__unique_ptr_std__tuple__lambda_1ee3660224f477add4b6d3886ad28d9c__charconst__std__default_delete_std__tuple__lambda_1ee3660224f477add4b6d3886ad28d9c__charconst____,
                1,
                true,
                false,
                0xBF5C001CD8F3AA23,
                0xBF5C001CD8F3AA23 },
            { "std___Pad", &RE::RTTI::std___Pad, 1, true, false, 0x043AA755C830E27A, 0x043AA755C830E27A },
            { "std___Ref_count_BSPlatform__BSReleaseNote_", &RE::RTTI::std___Ref_count_BSPlatform__BSReleaseNote_, 1, true, false, 0x6803F521AF85C863, 0x6803F521AF85C863 },
            { "std___Ref_count_obj_BNETRequester__BundlePreviewRequestResponse_",
                &RE::RTTI::std___Ref_count_obj_BNETRequester__BundlePreviewRequestResponse_,
                1,
                true,
                false,
                0x453B4FFB22738C93,
                0x453B4FFB22738C93 },
            { "std___Ref_count_obj_BNETRequester__CollectionListRequestResponse_",
                &RE::RTTI::std___Ref_count_obj_BNETRequester__CollectionListRequestResponse_,
                1,
                true,
                false,
                0xD390E0BFF358DF89,
                0xD390E0BFF358DF89 },
            { "std___Ref_count_obj_BNETRequester__CollectionRequestResponse_",
                &RE::RTTI::std___Ref_count_obj_BNETRequester__CollectionRequestResponse_,
                1,
                true,
                false,
                0xE23E1B964486EC35,
                0xE23E1B964486EC35 },
            { "std___Ref_count_obj_BNETRequester__CreationListRequestResponse_",
                &RE::RTTI::std___Ref_count_obj_BNETRequester__CreationListRequestResponse_,
                1,
                true,
                false,
                0x72CE699238F3E6BA,
                0x72CE699238F3E6BA },
            { "std___Ref_count_obj_BNETRequester__CreationRequestResponse_",
                &RE::RTTI::std___Ref_count_obj_BNETRequester__CreationRequestResponse_,
                1,
                true,
                false,
                0x59DBE903AE581DD2,
                0x59DBE903AE581DD2 },
            { "std___Ref_count_obj_BNETRequester__ImageRequestResponse_",
                &RE::RTTI::std___Ref_count_obj_BNETRequester__ImageRequestResponse_,
                1,
                true,
                false,
                0x06D3205EDBF457D8,
                0x06D3205EDBF457D8 },
            { "std___Ref_count_obj_BNETRequester__IntRequestResponse_",
                &RE::RTTI::std___Ref_count_obj_BNETRequester__IntRequestResponse_,
                1,
                true,
                false,
                0x64C399FE5D3A141C,
                0x64C399FE5D3A141C },
            { "std___Ref_count_obj_BNETRequester__LegalDocumentListRequestResponse_",
                &RE::RTTI::std___Ref_count_obj_BNETRequester__LegalDocumentListRequestResponse_,
                1,
                true,
                false,
                0x3BA7C9F497BC624B,
                0x3BA7C9F497BC624B },
            { "std___Ref_count_obj_BNETRequester__ModListRequestResponse_",
                &RE::RTTI::std___Ref_count_obj_BNETRequester__ModListRequestResponse_,
                1,
                true,
                false,
                0x80D30A401E1AFA1F,
                0x80D30A401E1AFA1F },
            { "std___Ref_count_obj_BNETRequester__ModRequestResponse_",
                &RE::RTTI::std___Ref_count_obj_BNETRequester__ModRequestResponse_,
                1,
                true,
                false,
                0x52D45E782D8B2C37,
                0x52D45E782D8B2C37 },
            { "std___Ref_count_obj_BNETRequester__RequestResponse_",
                &RE::RTTI::std___Ref_count_obj_BNETRequester__RequestResponse_,
                1,
                true,
                false,
                0xF5BBF8010D259359,
                0xF5BBF8010D259359 },
            { "std___Ref_count_obj_BNETRequester__StreamRequestResponse_",
                &RE::RTTI::std___Ref_count_obj_BNETRequester__StreamRequestResponse_,
                1,
                true,
                false,
                0x85050B61CD636DC1,
                0x85050B61CD636DC1 },
            { "std___Ref_count_obj_BNETRequester__StringListRequestResponse_",
                &RE::RTTI::std___Ref_count_obj_BNETRequester__StringListRequestResponse_,
                1,
                true,
                false,
                0x5C48098B1FEAE21E,
                0x5C48098B1FEAE21E },
            { "std___Ref_count_obj_BNETRequester__StringRequestResponse_",
                &RE::RTTI::std___Ref_count_obj_BNETRequester__StringRequestResponse_,
                1,
                true,
                false,
                0x95FB1E1B6A8E9F96,
                0x95FB1E1B6A8E9F96 },
            { "std___Ref_count_obj_BNETRequester__StringStringRequestResponse_",
                &RE::RTTI::std___Ref_count_obj_BNETRequester__StringStringRequestResponse_,
                1,
                true,
                false,
                0xFBA7ABFAF8B17F7D,
                0xFBA7ABFAF8B17F7D },
            { "std___Ref_count_obj_BNETRequester__UInt32ListRequestResponse_",
                &RE::RTTI::std___Ref_count_obj_BNETRequester__UInt32ListRequestResponse_,
                1,
                true,
                false,
                0xC40E263E3D0F74AA,
                0xC40E263E3D0F74AA },
            { "std___Ref_count_obj_BSPlatform__BSMarketplaceImage_",
                &RE::RTTI::std___Ref_count_obj_BSPlatform__BSMarketplaceImage_,
                1,
                true,
                false,
                0xC7E2E0164DB03008,
                0xC7E2E0164DB03008 },
            { "std___Ref_count_obj_BSPlatform__contentFetchHandler_",
                &RE::RTTI::std___Ref_count_obj_BSPlatform__contentFetchHandler_,
                1,
                true,
                false,
                0x596E470BD2AF4492,
                0x596E470BD2AF4492 },
            { "std___Ref_count_obj_BSPlatform__pagedAuthorContentSearch_",
                &RE::RTTI::std___Ref_count_obj_BSPlatform__pagedAuthorContentSearch_,
                1,
                true,
                false,
                0x576645005E120A5F,
                0x576645005E120A5F },
            { "std___Ref_count_obj_BSPlatform__pagedContentSearch_",
                &RE::RTTI::std___Ref_count_obj_BSPlatform__pagedContentSearch_,
                1,
                true,
                false,
                0x9FF8475FD28D46EC,
                0x9FF8475FD28D46EC },
            { "std___Ref_count_obj_BSPlatform__pagedPlayerContentSearchBundles_",
                &RE::RTTI::std___Ref_count_obj_BSPlatform__pagedPlayerContentSearchBundles_,
                1,
                true,
                false,
                0xA027A63619397606,
                0xA027A63619397606 },
            { "std___Ref_count_obj_BSPlatform__pagedPlayerContentSearch_",
                &RE::RTTI::std___Ref_count_obj_BSPlatform__pagedPlayerContentSearch_,
                1,
                true,
                false,
                0x5BF0C2A205043C69,
                0x5BF0C2A205043C69 },
            { "std___Ref_count_obj_BSPlatform__searchResultHandler_",
                &RE::RTTI::std___Ref_count_obj_BSPlatform__searchResultHandler_,
                1,
                true,
                false,
                0x0ED03C6853FEAA54,
                0x0ED03C6853FEAA54 },
            { "std___Ref_count_obj_MarketplaceEvent__make_EventHandlerEnabler_",
                &RE::RTTI::std___Ref_count_obj_MarketplaceEvent__make_EventHandlerEnabler_,
                1,
                true,
                false,
                0x0D2440684F69BEE9,
                0x0D2440684F69BEE9 },
            { "std___Ref_count_obj_cpr__Session_", &RE::RTTI::std___Ref_count_obj_cpr__Session_, 1, true, false, 0x83B290FA68D1DECA, 0x83B290FA68D1DECA },
            { "std___Ref_count_obj_nlohmann__detail__input_buffer_adapter_",
                &RE::RTTI::std___Ref_count_obj_nlohmann__detail__input_buffer_adapter_,
                1,
                true,
                false,
                0x5014781E048DA7D2,
                0x5014781E048DA7D2 },
            { "std___Ref_count_obj_nlohmann__detail__output_string_adapter_char_std__basic_string_char_std__char_traits_char__std__allocator_char____",
                &RE::RTTI::std___Ref_count_obj_nlohmann__detail__output_string_adapter_char_std__basic_string_char_std__char_traits_char__std__allocator_char____,
                1,
                true,
                false,
                0x4EAE5185BB8F7C44,
                0x4EAE5185BB8F7C44 },
            { "std___Ref_count_obj_std__basic_string_char_std__char_traits_char__std__allocator_char__const_",
                &RE::RTTI::std___Ref_count_obj_std__basic_string_char_std__char_traits_char__std__allocator_char__const_,
                1,
                true,
                false,
                0xDF5C39CEE8DADA65,
                0xDF5C39CEE8DADA65 },
            { "std___Ref_count_resource_unsignedchar__lambda_d87e5165e8580a06382cfba18d28ca5f__",
                &RE::RTTI::std___Ref_count_resource_unsignedchar__lambda_d87e5165e8580a06382cfba18d28ca5f__,
                1,
                true,
                false,
                0x993FFD6027A3E320,
                0x993FFD6027A3E320 },
            { "std___Ref_count_resource_unsignedchar__lambda_dc2c6e289b47090a5dc26099a3758499__",
                &RE::RTTI::std___Ref_count_resource_unsignedchar__lambda_dc2c6e289b47090a5dc26099a3758499__,
                1,
                true,
                false,
                0x5FD9342A9026E1A8,
                0x5FD9342A9026E1A8 },
            { "std__basic_ifstream_char_std__char_traits_char__",
                &RE::RTTI::std__basic_ifstream_char_std__char_traits_char__,
                1,
                true,
                false,
                0xA27039F68C81B4C2,
                0xA27039F68C81B4C2 },
            { "std__basic_istringstream_char_std__char_traits_char__std__allocator_char__",
                &RE::RTTI::std__basic_istringstream_char_std__char_traits_char__std__allocator_char__,
                1,
                true,
                false,
                0xED558B9E3823A609,
                0xED558B9E3823A609 },
            { "std__overflow_error", &RE::RTTI::std__overflow_error, 1, true, false, 0xC852DB5DF9C11EFF, 0xC852DB5DF9C11EFF },
            { "std__runtime_error", &RE::RTTI::std__runtime_error, 1, true, false, 0x6CFE7D893B7C473F, 0x6CFE7D893B7C473F },
            { "std__underflow_error", &RE::RTTI::std__underflow_error, 1, true, false, 0x5DEBC231890D8391, 0x5DEBC231890D8391 },
            { "stl____DefaultThreadPool", &RE::RTTI::stl____DefaultThreadPool, 1, true, false, 0xE2B52FF5A66768BD, 0xE2B52FF5A66768BD },
            { "stl__thread_pool", &RE::RTTI::stl__thread_pool, 1, true, false, 0xB266D3F567ED6A51, 0xB266D3F567ED6A51 },
            { "stl__unique_function_impl__detail__ITypeErasedFunc_bool_",
                &RE::RTTI::stl__unique_function_impl__detail__ITypeErasedFunc_bool_,
                1,
                true,
                false,
                0xA1BC8A4C3E126459,
                0xA1BC8A4C3E126459 },
            { "stl__unique_function_impl__detail__ITypeErasedFunc_stl__optional_ClientBIMetrics__HeartBeat__Metrics__",
                &RE::RTTI::stl__unique_function_impl__detail__ITypeErasedFunc_stl__optional_ClientBIMetrics__HeartBeat__Metrics__,
                1,
                true,
                false,
                0xB7DD180C2719471D,
                0xB7DD180C2719471D },
            { "stl__unique_function_impl__detail__ITypeErasedFunc_void_",
                &RE::RTTI::stl__unique_function_impl__detail__ITypeErasedFunc_void_,
                1,
                true,
                false,
                0x5E967BAC6F7F9008,
                0x5E967BAC6F7F9008 },
            { "stl__unique_function_impl__detail__TypeErasedFuncImpl__lambda_45ef84931dabffb562e06d7529060cdf__void_",
                &RE::RTTI::stl__unique_function_impl__detail__TypeErasedFuncImpl__lambda_45ef84931dabffb562e06d7529060cdf__void_,
                1,
                true,
                false,
                0x77F3EEEEFE4B2B07,
                0x77F3EEEEFE4B2B07 },
            { "stl__unique_function_impl__detail__TypeErasedFuncImpl__lambda_4cca4093247e06a30d9245b32ecdcef4__void_",
                &RE::RTTI::stl__unique_function_impl__detail__TypeErasedFuncImpl__lambda_4cca4093247e06a30d9245b32ecdcef4__void_,
                1,
                true,
                false,
                0x90049DC94CC30701,
                0x90049DC94CC30701 },
            { "stl__unique_function_impl__detail__TypeErasedFuncImpl__lambda_60302739546501aa02ae2bfdd4df4525__void_",
                &RE::RTTI::stl__unique_function_impl__detail__TypeErasedFuncImpl__lambda_60302739546501aa02ae2bfdd4df4525__void_,
                1,
                true,
                false,
                0x0F9EB1B2BC610394,
                0x0F9EB1B2BC610394 },
            { "stl__unique_function_impl__detail__TypeErasedFuncImpl__lambda_6424b75f6baa5ca59bd0c2549ac3db5f__void_",
                &RE::RTTI::stl__unique_function_impl__detail__TypeErasedFuncImpl__lambda_6424b75f6baa5ca59bd0c2549ac3db5f__void_,
                1,
                true,
                false,
                0x2B0028ECA4CC776D,
                0x2B0028ECA4CC776D },
            { "stl__unique_function_impl__detail__TypeErasedFuncImpl__lambda_bb23c76ad607435c45434a5678a260c3__bool_",
                &RE::RTTI::stl__unique_function_impl__detail__TypeErasedFuncImpl__lambda_bb23c76ad607435c45434a5678a260c3__bool_,
                1,
                true,
                false,
                0x911AE71B466723C8,
                0x911AE71B466723C8 },
            { "stl__unique_function_impl__detail__TypeErasedFuncImpl__lambda_c7f4e832f5036fb4a2250ca3b5ee2522__void_",
                &RE::RTTI::stl__unique_function_impl__detail__TypeErasedFuncImpl__lambda_c7f4e832f5036fb4a2250ca3b5ee2522__void_,
                1,
                true,
                false,
                0x351550767010BB96,
                0x351550767010BB96 },
            { "stl__unique_function_impl__detail__TypeErasedFuncImpl__lambda_d98f73bf2d8fe256dab53061350bc935__void_",
                &RE::RTTI::stl__unique_function_impl__detail__TypeErasedFuncImpl__lambda_d98f73bf2d8fe256dab53061350bc935__void_,
                1,
                true,
                false,
                0x7CDAF746C59E4F64,
                0x7CDAF746C59E4F64 },
            { "stl__unique_function_impl__detail__TypeErasedFuncImpl__lambda_e05b5d316d57cfd08877bb4e1aa8db9e__void_",
                &RE::RTTI::stl__unique_function_impl__detail__TypeErasedFuncImpl__lambda_e05b5d316d57cfd08877bb4e1aa8db9e__void_,
                1,
                true,
                false,
                0xB86484D59A8C9189,
                0xB86484D59A8C9189 },
            { "stl__unique_function_impl__detail__TypeErasedFuncImpl__lambda_eaea43411fd02408ba255dd4ade0107a__bool_",
                &RE::RTTI::stl__unique_function_impl__detail__TypeErasedFuncImpl__lambda_eaea43411fd02408ba255dd4ade0107a__bool_,
                1,
                true,
                false,
                0xC258DA63A226E647,
                0xC258DA63A226E647 },
            { "stl__unique_function_impl__detail__TypeErasedFuncImpl__lambda_fad81f0f8f3e1bbc4511e296982f7793__void_",
                &RE::RTTI::stl__unique_function_impl__detail__TypeErasedFuncImpl__lambda_fad81f0f8f3e1bbc4511e296982f7793__void_,
                1,
                true,
                false,
                0x309F140941AAD113,
                0x309F140941AAD113 },
            { "stl__unique_function_impl__detail__TypeErasedFuncImpl_stl__optional_ClientBIMetrics__HeartBeat__Metrics____void__stl__optional_ClientBIMetrics__HeartBeat__Metrics_"
              "_",
                &RE::RTTI::
                    stl__unique_function_impl__detail__TypeErasedFuncImpl_stl__optional_ClientBIMetrics__HeartBeat__Metrics____void__stl__optional_ClientBIMetrics__HeartBeat__Metrics__,
                1,
                true,
                false,
                0x5E929D29189857A8,
                0x5E929D29189857A8 },
            { "void___BSPlatform__BNetResult_unsigned__int64_BSPlatform__BNetStreamStatus_unsignedchar_unsigned__int64_",
                &RE::RTTI::void___BSPlatform__BNetResult_unsigned__int64_BSPlatform__BNetStreamStatus_unsignedchar_unsigned__int64_,
                1,
                true,
                false,
                0x88406A51F41A5D6C,
                0x88406A51F41A5D6C },
            { "void___BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSUserContentCollectionconst_",
                &RE::RTTI::void___BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSUserContentCollectionconst_,
                1,
                true,
                false,
                0x36FE8E9569E65F2F,
                0x36FE8E9569E65F2F },
            { "void___BSPlatform__BNetResult_unsigned__int64_BSPlatform__Vccs__BundlePreviewInfo_",
                &RE::RTTI::void___BSPlatform__BNetResult_unsigned__int64_BSPlatform__Vccs__BundlePreviewInfo_,
                1,
                true,
                false,
                0x02CA04DD04FC397C,
                0x02CA04DD04FC397C },
            { "void___BSPlatform__BNetResult_unsigned__int64_BSTArray_BSFixedString_BSTArrayHeapAllocator_const_",
                &RE::RTTI::void___BSPlatform__BNetResult_unsigned__int64_BSTArray_BSFixedString_BSTArrayHeapAllocator_const_,
                1,
                true,
                false,
                0x1E808DB4AFA4947B,
                0x1E808DB4AFA4947B },
            { "void___BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContentCollection_BSTArrayHeapAllocator_const_",
                &RE::RTTI::void___BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContentCollection_BSTArrayHeapAllocator_const_,
                1,
                true,
                false,
                0x7E3E1E2429827AA6,
                0x7E3E1E2429827AA6 },
            { "void___BSPlatform__BNetResult_unsigned__int64_BSTArray_unsignedint_BSTArrayHeapAllocator_const_",
                &RE::RTTI::void___BSPlatform__BNetResult_unsigned__int64_BSTArray_unsignedint_BSTArrayHeapAllocator_const_,
                1,
                true,
                false,
                0x8B0030F42150406C,
                0x8B0030F42150406C },
            { "void___BSPlatform__BNetResult_unsigned__int64_charconst_charconst_",
                &RE::RTTI::void___BSPlatform__BNetResult_unsigned__int64_charconst_charconst_,
                1,
                true,
                false,
                0x2080C5253E2E1660,
                0x2080C5253E2E1660 },
            { "void___BSPlatform__BNetResult_unsigned__int64_charconst_std__vector_BSPlatform__BSEntitlementMapping_std__allocator_BSPlatform__BSEntitlementMapping___",
                &RE::RTTI::void___BSPlatform__BNetResult_unsigned__int64_charconst_std__vector_BSPlatform__BSEntitlementMapping_std__allocator_BSPlatform__BSEntitlementMapping___,
                1,
                true,
                false,
                0x7FEE8E7AD68F894D,
                0x7FEE8E7AD68F894D },
            { "void___BSPlatform__BNetResult_unsigned__int64_std__shared_ptr_void__unsigned__int64_",
                &RE::RTTI::void___BSPlatform__BNetResult_unsigned__int64_std__shared_ptr_void__unsigned__int64_,
                1,
                true,
                false,
                0xC56FF637B0A82794,
                0xC56FF637B0A82794 },
            { "void___BSTArray_BSPlatform__BSContentId_BSTArrayHeapAllocator_const_",
                &RE::RTTI::void___BSTArray_BSPlatform__BSContentId_BSTArrayHeapAllocator_const_,
                1,
                true,
                false,
                0x6127FF5898C825E5,
                0x6127FF5898C825E5 },
            { "void___DownloadAll__DownloadAllResult_BSPlatform__BNetResult_unsignedint_",
                &RE::RTTI::void___DownloadAll__DownloadAllResult_BSPlatform__BNetResult_unsignedint_,
                1,
                true,
                false,
                0xB8EA7AE33A5837B4,
                0xB8EA7AE33A5837B4 },
            { "void___MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___"
              "MarketplaceEvent__MARKETPLACE_REQUEST_RESULT_",
                &RE::RTTI::
                    void___MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT_,
                1,
                true,
                false,
                0xE088ACE8CCB352CF,
                0xE088ACE8CCB352CF },
            { "void___Upsell__UpsellResult_bool_", &RE::RTTI::void___Upsell__UpsellResult_bool_, 1, true, false, 0xF06E00BB184FC9A9, 0xF06E00BB184FC9A9 },
            { "void___charconst_bool_", &RE::RTTI::void___charconst_bool_, 1, true, false, 0xC09C1314AE411D60, 0xC09C1314AE411D60 },
            { "void___cpr__CurlHolder_", &RE::RTTI::void___cpr__CurlHolder_, 1, true, false, 0x3ED89CA7E07E23F6, 0x3ED89CA7E07E23F6 },
            { "ArrowScroller", RE::VTABLE::ArrowScroller.data(), RE::VTABLE::ArrowScroller.size(), false, false, 0x4C36E29374D94ECC, 0x4C36E29374D94ECC },
            { "BNETSystem__ConfirmResetCallback",
                RE::VTABLE::BNETSystem__ConfirmResetCallback.data(),
                RE::VTABLE::BNETSystem__ConfirmResetCallback.size(),
                false,
                false,
                0xE359F3A02FAD492C,
                0xE359F3A02FAD492C },
            { "BSInputEnableManager__DebugNameFunctor__lambda_f6cd6ece405e8e9125f3eafb02b3651f__",
                RE::VTABLE::BSInputEnableManager__DebugNameFunctor__lambda_f6cd6ece405e8e9125f3eafb02b3651f__.data(),
                RE::VTABLE::BSInputEnableManager__DebugNameFunctor__lambda_f6cd6ece405e8e9125f3eafb02b3651f__.size(),
                false,
                false,
                0xD565F492851AD30E,
                0x2300A1B5492025FD },
            { "BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BNetStreamStatus_unsignedchar_unsigned__int64___",
                RE::VTABLE::BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BNetStreamStatus_unsignedchar_unsigned__int64___
                    .data(),
                RE::VTABLE::BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BNetStreamStatus_unsignedchar_unsigned__int64___
                    .size(),
                false,
                false,
                0xD70951EAD3B1B087,
                0xD70951EAD3B1B087 },
            { "BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSContentId___",
                RE::VTABLE::BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSContentId___.data(),
                RE::VTABLE::BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSContentId___.size(),
                false,
                false,
                0x744F07F88C9B69D8,
                0x744F07F88C9B69D8 },
            { "BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSUserContentCollectionconst___",
                RE::VTABLE::BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSUserContentCollectionconst___.data(),
                RE::VTABLE::BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSUserContentCollectionconst___.size(),
                false,
                false,
                0x891F5BB8D7B95924,
                0x891F5BB8D7B95924 },
            { "BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSUserContentconst___",
                RE::VTABLE::BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSUserContentconst___.data(),
                RE::VTABLE::BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSUserContentconst___.size(),
                false,
                true,
                0x3CACFA7122717F04,
                0x3CACFA7122717F04 },
            { "BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSEntitlement_BSTArrayHeapAllocator_const___",
                RE::VTABLE::BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSEntitlement_BSTArrayHeapAllocator_const___
                    .data(),
                RE::VTABLE::BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSEntitlement_BSTArrayHeapAllocator_const___
                    .size(),
                false,
                false,
                0xBBBDFAF3647736D5,
                0xBBBDFAF3647736D5 },
            { "BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSLegalDocument_BSTArrayHeapAllocator_const___",
                RE::VTABLE::BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSLegalDocument_BSTArrayHeapAllocator_const___
                    .data(),
                RE::VTABLE::BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSLegalDocument_BSTArrayHeapAllocator_const___
                    .size(),
                false,
                true,
                0x0B1406F891DE4896,
                0x0B1406F891DE4896 },
            { "BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContentCollection_BSTArrayHeapAllocator_const___",
                RE::VTABLE::
                    BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContentCollection_BSTArrayHeapAllocator_const___
                        .data(),
                RE::VTABLE::
                    BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContentCollection_BSTArrayHeapAllocator_const___
                        .size(),
                false,
                false,
                0x20D7405C20229012,
                0x20D7405C20229012 },
            { "BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const___",
                RE::VTABLE::BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const___
                    .data(),
                RE::VTABLE::BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const___
                    .size(),
                false,
                true,
                0x8FBB877BD248124A,
                0x8FBB877BD248124A },
            { "BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__ContentIdResolution_BSTArrayHeapAllocator_const___",
                RE::VTABLE::
                    BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__ContentIdResolution_BSTArrayHeapAllocator_const___
                        .data(),
                RE::VTABLE::
                    BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__ContentIdResolution_BSTArrayHeapAllocator_const___
                        .size(),
                false,
                false,
                0xD72788377C0033CE,
                0xD72788377C0033CE },
            { "BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64___",
                RE::VTABLE::BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64___.data(),
                RE::VTABLE::BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64___.size(),
                false,
                true,
                0x71899E19866D0675,
                0x71899E19866D0675 },
            { "BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_bool___",
                RE::VTABLE::BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_bool___.data(),
                RE::VTABLE::BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_bool___.size(),
                false,
                false,
                0x3DC892953CE4EBEE,
                0x3DC892953CE4EBEE },
            { "BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_charconst___",
                RE::VTABLE::BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_charconst___.data(),
                RE::VTABLE::BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_charconst___.size(),
                false,
                true,
                0x0EBC3921C6E5505E,
                0x0EBC3921C6E5505E },
            { "BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_charconst_charconst___",
                RE::VTABLE::BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_charconst_charconst___.data(),
                RE::VTABLE::BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_charconst_charconst___.size(),
                false,
                false,
                0x32E1F625A430EA36,
                0x32E1F625A430EA36 },
            { "BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_int___",
                RE::VTABLE::BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_int___.data(),
                RE::VTABLE::BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_int___.size(),
                false,
                false,
                0x0CD42FFEBAEFA59D,
                0x0CD42FFEBAEFA59D },
            { "BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_std__shared_ptr_void__unsigned__int64___",
                RE::VTABLE::BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_std__shared_ptr_void__unsigned__int64___.data(),
                RE::VTABLE::BSPlatform__BSAsyncRequest_std__function_void_BSPlatform__BNetResult_unsigned__int64_std__shared_ptr_void__unsigned__int64___.size(),
                false,
                false,
                0x0957619E6FDBA6B8,
                0x0957619E6FDBA6B8 },
            { "BSPlatform__BSBNETFile__marketplaceDownload",
                RE::VTABLE::BSPlatform__BSBNETFile__marketplaceDownload.data(),
                RE::VTABLE::BSPlatform__BSBNETFile__marketplaceDownload.size(),
                false,
                false,
                0xED88340DF37B8C5C,
                0xED88340DF37B8C5C },
            { "BSPlatform__BSBNETFile__marketplaceDownload__marketplaceModDownload__marketplaceDownloadRequest",
                RE::VTABLE::BSPlatform__BSBNETFile__marketplaceDownload__marketplaceModDownload__marketplaceDownloadRequest.data(),
                RE::VTABLE::BSPlatform__BSBNETFile__marketplaceDownload__marketplaceModDownload__marketplaceDownloadRequest.size(),
                false,
                false,
                0x6E9C2E9EE207C0CD,
                0x6E9C2E9EE207C0CD },
            { "BSPlatform__BSBNETFile__marketplaceDownload__marketplaceModStream__marketplaceStreamRequest",
                RE::VTABLE::BSPlatform__BSBNETFile__marketplaceDownload__marketplaceModStream__marketplaceStreamRequest.data(),
                RE::VTABLE::BSPlatform__BSBNETFile__marketplaceDownload__marketplaceModStream__marketplaceStreamRequest.size(),
                false,
                false,
                0x558F98F18B14CE65,
                0x558F98F18B14CE65 },
            { "BSPlatform__BSBNETImage",
                RE::VTABLE::BSPlatform__BSBNETImage.data(),
                RE::VTABLE::BSPlatform__BSBNETImage.size(),
                false,
                false,
                0xE3FFA110440B43C0,
                0xE3FFA110440B43C0 },
            { "BSPlatform__BSMarketplaceImage",
                RE::VTABLE::BSPlatform__BSMarketplaceImage.data(),
                RE::VTABLE::BSPlatform__BSMarketplaceImage.size(),
                false,
                false,
                0xA7BE2A38ADFDA2E2,
                0xA7BE2A38ADFDA2E2 },
            { "BSPlatform__BSMarketplaceUploader",
                RE::VTABLE::BSPlatform__BSMarketplaceUploader.data(),
                RE::VTABLE::BSPlatform__BSMarketplaceUploader.size(),
                false,
                false,
                0xC3D5DA8A07D869F5,
                0xC3D5DA8A07D869F5 },
            { "BSPlatform__BSUploadWithProgressRequest",
                RE::VTABLE::BSPlatform__BSUploadWithProgressRequest.data(),
                RE::VTABLE::BSPlatform__BSUploadWithProgressRequest.size(),
                false,
                false,
                0x5BED23D82A58D8F3,
                0x5BED23D82A58D8F3 },
            { "BSPlatform__BSUserContent",
                RE::VTABLE::BSPlatform__BSUserContent.data(),
                RE::VTABLE::BSPlatform__BSUserContent.size(),
                false,
                false,
                0xB51308BFB964903A,
                0xB51308BFB964903A },
            { "BSPlatform__BSUserContentCollection",
                RE::VTABLE::BSPlatform__BSUserContentCollection.data(),
                RE::VTABLE::BSPlatform__BSUserContentCollection.size(),
                false,
                false,
                0xEE59C01228D35E2A,
                0xEE59C01228D35E2A },
            { "BSPlatform__BSUserContentOperations",
                RE::VTABLE::BSPlatform__BSUserContentOperations.data(),
                RE::VTABLE::BSPlatform__BSUserContentOperations.size(),
                false,
                false,
                0xC09E0D43ABD895DC,
                0xC09E0D43ABD895DC },
            { "BSPlatform__BSUserContentSearcherAgent",
                RE::VTABLE::BSPlatform__BSUserContentSearcherAgent.data(),
                RE::VTABLE::BSPlatform__BSUserContentSearcherAgent.size(),
                false,
                false,
                0x8456B0FD40E4F2D6,
                0x8456B0FD40E4F2D6 },
            { "BSResource__ArchiveIDConverter",
                RE::VTABLE::BSResource__ArchiveIDConverter.data(),
                RE::VTABLE::BSResource__ArchiveIDConverter.size(),
                false,
                false,
                0x31CB1049630CB62F,
                0x31CB1049630CB62F },
            { "BSScript__Internal__CachedErrorMessageImpl__lambda_10b40cb1b0f1280f7fc46679180ed3dc__",
                RE::VTABLE::BSScript__Internal__CachedErrorMessageImpl__lambda_10b40cb1b0f1280f7fc46679180ed3dc__.data(),
                RE::VTABLE::BSScript__Internal__CachedErrorMessageImpl__lambda_10b40cb1b0f1280f7fc46679180ed3dc__.size(),
                false,
                false,
                0xCFEB5C8434ABF386,
                0x359B18946D6DDC3F },
            { "BSScript__Internal__CachedErrorMessageImpl__lambda_11c144ce5dbf2dd35c03318179f5e31c__",
                RE::VTABLE::BSScript__Internal__CachedErrorMessageImpl__lambda_11c144ce5dbf2dd35c03318179f5e31c__.data(),
                RE::VTABLE::BSScript__Internal__CachedErrorMessageImpl__lambda_11c144ce5dbf2dd35c03318179f5e31c__.size(),
                false,
                false,
                0x91509408F95CCC4F,
                0x0C5C7D43ED766DF5 },
            { "BSScript__Internal__CachedErrorMessageImpl__lambda_20a6b28613c5cca41403cd21ebcc7290__",
                RE::VTABLE::BSScript__Internal__CachedErrorMessageImpl__lambda_20a6b28613c5cca41403cd21ebcc7290__.data(),
                RE::VTABLE::BSScript__Internal__CachedErrorMessageImpl__lambda_20a6b28613c5cca41403cd21ebcc7290__.size(),
                false,
                false,
                0x74A47C8B3D3BB94F,
                0xA89453188765C9AE },
            { "BSScript__Internal__CachedErrorMessageImpl__lambda_2233f7897dd1a013ebc62b4222750e73__",
                RE::VTABLE::BSScript__Internal__CachedErrorMessageImpl__lambda_2233f7897dd1a013ebc62b4222750e73__.data(),
                RE::VTABLE::BSScript__Internal__CachedErrorMessageImpl__lambda_2233f7897dd1a013ebc62b4222750e73__.size(),
                false,
                false,
                0x45A932942C357620,
                0x4E488FBFAE99BF02 },
            { "BSScript__Internal__CachedErrorMessageImpl__lambda_467f33920400e07f0f7e21f431d642f2__",
                RE::VTABLE::BSScript__Internal__CachedErrorMessageImpl__lambda_467f33920400e07f0f7e21f431d642f2__.data(),
                RE::VTABLE::BSScript__Internal__CachedErrorMessageImpl__lambda_467f33920400e07f0f7e21f431d642f2__.size(),
                false,
                false,
                0x4910D47AE0C4470F,
                0x912B02AC2C5312EB },
            { "BSScript__Internal__CachedErrorMessageImpl__lambda_494ad198433eab4672fea724684064a4__",
                RE::VTABLE::BSScript__Internal__CachedErrorMessageImpl__lambda_494ad198433eab4672fea724684064a4__.data(),
                RE::VTABLE::BSScript__Internal__CachedErrorMessageImpl__lambda_494ad198433eab4672fea724684064a4__.size(),
                false,
                false,
                0xA2B9E1EFF5ADD471,
                0x83FA37F0D9501748 },
            { "BSScript__Internal__CachedErrorMessageImpl__lambda_533d3654304fca021a7e28551fd258a1__",
                RE::VTABLE::BSScript__Internal__CachedErrorMessageImpl__lambda_533d3654304fca021a7e28551fd258a1__.data(),
                RE::VTABLE::BSScript__Internal__CachedErrorMessageImpl__lambda_533d3654304fca021a7e28551fd258a1__.size(),
                false,
                false,
                0xFE2F633290575B7E,
                0xE723069B0C92AAA5 },
            { "BSScript__Internal__CachedErrorMessageImpl__lambda_5659e34e02e168a613e114dd007a2a26__",
                RE::VTABLE::BSScript__Internal__CachedErrorMessageImpl__lambda_5659e34e02e168a613e114dd007a2a26__.data(),
                RE::VTABLE::BSScript__Internal__CachedErrorMessageImpl__lambda_5659e34e02e168a613e114dd007a2a26__.size(),
                false,
                false,
                0x8126C91081B1DE19,
                0x4A19C336386C857F },
            { "BSScript__Internal__CachedErrorMessageImpl__lambda_5d42655bd2711ac9bd1e21335a88aa52__",
                RE::VTABLE::BSScript__Internal__CachedErrorMessageImpl__lambda_5d42655bd2711ac9bd1e21335a88aa52__.data(),
                RE::VTABLE::BSScript__Internal__CachedErrorMessageImpl__lambda_5d42655bd2711ac9bd1e21335a88aa52__.size(),
                false,
                false,
                0x831DD1506B152B09,
                0x95D4D1244686D28D },
            { "BSScript__Internal__CachedErrorMessageImpl__lambda_768822226d739a0c6e90abd4cf52d1ac__",
                RE::VTABLE::BSScript__Internal__CachedErrorMessageImpl__lambda_768822226d739a0c6e90abd4cf52d1ac__.data(),
                RE::VTABLE::BSScript__Internal__CachedErrorMessageImpl__lambda_768822226d739a0c6e90abd4cf52d1ac__.size(),
                false,
                false,
                0x0191A082F6F5EEFE,
                0x3F803309E26D6670 },
            { "BSScript__Internal__CachedErrorMessageImpl__lambda_7c2c43a9342eb8833cf4f1c35a618726__",
                RE::VTABLE::BSScript__Internal__CachedErrorMessageImpl__lambda_7c2c43a9342eb8833cf4f1c35a618726__.data(),
                RE::VTABLE::BSScript__Internal__CachedErrorMessageImpl__lambda_7c2c43a9342eb8833cf4f1c35a618726__.size(),
                false,
                false,
                0xB183D5000CC73784,
                0x1FE5CD266D401CBA },
            { "BSScript__Internal__CachedErrorMessageImpl__lambda_7e8a3fb7f0498594e6aa8811435060ca__",
                RE::VTABLE::BSScript__Internal__CachedErrorMessageImpl__lambda_7e8a3fb7f0498594e6aa8811435060ca__.data(),
                RE::VTABLE::BSScript__Internal__CachedErrorMessageImpl__lambda_7e8a3fb7f0498594e6aa8811435060ca__.size(),
                false,
                false,
                0x0634DEBBAAC5387B,
                0x5B930515BED9C269 },
            { "BSScript__Internal__CachedErrorMessageImpl__lambda_8b75fb7b8adf471b75c59bbbb29050d2__",
                RE::VTABLE::BSScript__Internal__CachedErrorMessageImpl__lambda_8b75fb7b8adf471b75c59bbbb29050d2__.data(),
                RE::VTABLE::BSScript__Internal__CachedErrorMessageImpl__lambda_8b75fb7b8adf471b75c59bbbb29050d2__.size(),
                false,
                false,
                0x801F12ABDAD056B9,
                0x73EA22482F9B9DD9 },
            { "BSScript__Internal__CachedErrorMessageImpl__lambda_9f3d910333d3588e512c83f5581ae725__",
                RE::VTABLE::BSScript__Internal__CachedErrorMessageImpl__lambda_9f3d910333d3588e512c83f5581ae725__.data(),
                RE::VTABLE::BSScript__Internal__CachedErrorMessageImpl__lambda_9f3d910333d3588e512c83f5581ae725__.size(),
                false,
                false,
                0xFCE486D611B1E8E5,
                0x875790E520094214 },
            { "BSScript__Internal__CachedErrorMessageImpl__lambda_a09774a8f4da69b318061704c0d756ca__",
                RE::VTABLE::BSScript__Internal__CachedErrorMessageImpl__lambda_a09774a8f4da69b318061704c0d756ca__.data(),
                RE::VTABLE::BSScript__Internal__CachedErrorMessageImpl__lambda_a09774a8f4da69b318061704c0d756ca__.size(),
                false,
                false,
                0x825813D36D30F880,
                0xCFEC57ECE3539FDA },
            { "BSScript__Internal__CachedErrorMessageImpl__lambda_a17ca3058d703ad8b712b005778f0f58__",
                RE::VTABLE::BSScript__Internal__CachedErrorMessageImpl__lambda_a17ca3058d703ad8b712b005778f0f58__.data(),
                RE::VTABLE::BSScript__Internal__CachedErrorMessageImpl__lambda_a17ca3058d703ad8b712b005778f0f58__.size(),
                false,
                false,
                0xBDDD56F5FD82787C,
                0x502D4543D25D17F4 },
            { "BSScript__Internal__CachedErrorMessageImpl__lambda_a67eb24eeff3dd61491beb7cd5d1210c__",
                RE::VTABLE::BSScript__Internal__CachedErrorMessageImpl__lambda_a67eb24eeff3dd61491beb7cd5d1210c__.data(),
                RE::VTABLE::BSScript__Internal__CachedErrorMessageImpl__lambda_a67eb24eeff3dd61491beb7cd5d1210c__.size(),
                false,
                false,
                0x07D80930BC9A1EB6,
                0xAC5736677A2C1BBD },
            { "BSScript__Internal__CachedErrorMessageImpl__lambda_ac9d1c015b1ce4b6e8e396a96b33397c__",
                RE::VTABLE::BSScript__Internal__CachedErrorMessageImpl__lambda_ac9d1c015b1ce4b6e8e396a96b33397c__.data(),
                RE::VTABLE::BSScript__Internal__CachedErrorMessageImpl__lambda_ac9d1c015b1ce4b6e8e396a96b33397c__.size(),
                false,
                false,
                0x862578825A431646,
                0xFE108AA685E57CF5 },
            { "BSScript__Internal__CachedErrorMessageImpl__lambda_afe24af08c8606322c0e3ea2716e9a6b__",
                RE::VTABLE::BSScript__Internal__CachedErrorMessageImpl__lambda_afe24af08c8606322c0e3ea2716e9a6b__.data(),
                RE::VTABLE::BSScript__Internal__CachedErrorMessageImpl__lambda_afe24af08c8606322c0e3ea2716e9a6b__.size(),
                false,
                false,
                0x7199D0B60717CC09,
                0xD837B73C88CF4D67 },
            { "BSScript__Internal__CachedErrorMessageImpl__lambda_b56ad233994849bac9c0ff30e90c9e36__",
                RE::VTABLE::BSScript__Internal__CachedErrorMessageImpl__lambda_b56ad233994849bac9c0ff30e90c9e36__.data(),
                RE::VTABLE::BSScript__Internal__CachedErrorMessageImpl__lambda_b56ad233994849bac9c0ff30e90c9e36__.size(),
                false,
                false,
                0x2971769FACD2056E,
                0xB8859F243A673385 },
            { "BSScript__Internal__CachedErrorMessageImpl__lambda_cebff80d595a3bcbb6b5d7e9eeb2691c__",
                RE::VTABLE::BSScript__Internal__CachedErrorMessageImpl__lambda_cebff80d595a3bcbb6b5d7e9eeb2691c__.data(),
                RE::VTABLE::BSScript__Internal__CachedErrorMessageImpl__lambda_cebff80d595a3bcbb6b5d7e9eeb2691c__.size(),
                false,
                false,
                0x4E029CE973FCD50B,
                0x8B36FF9FB65DA1DB },
            { "BSScript__Internal__CachedErrorMessageImpl__lambda_d1243bd1bb263421881e4fa53b47033f__",
                RE::VTABLE::BSScript__Internal__CachedErrorMessageImpl__lambda_d1243bd1bb263421881e4fa53b47033f__.data(),
                RE::VTABLE::BSScript__Internal__CachedErrorMessageImpl__lambda_d1243bd1bb263421881e4fa53b47033f__.size(),
                false,
                false,
                0x07E3801CE7C744B3,
                0x2550513F660E6F3C },
            { "BSScript__Internal__CachedErrorMessageImpl__lambda_d54e0c7acc92fa1a6e46f1448fe543ca__",
                RE::VTABLE::BSScript__Internal__CachedErrorMessageImpl__lambda_d54e0c7acc92fa1a6e46f1448fe543ca__.data(),
                RE::VTABLE::BSScript__Internal__CachedErrorMessageImpl__lambda_d54e0c7acc92fa1a6e46f1448fe543ca__.size(),
                false,
                false,
                0x1880915848D30F16,
                0xB840F937F960E86C },
            { "BSScript__Internal__CachedErrorMessageImpl__lambda_d724855b0a840db5f923f37991684e62__",
                RE::VTABLE::BSScript__Internal__CachedErrorMessageImpl__lambda_d724855b0a840db5f923f37991684e62__.data(),
                RE::VTABLE::BSScript__Internal__CachedErrorMessageImpl__lambda_d724855b0a840db5f923f37991684e62__.size(),
                false,
                false,
                0x196CEF35D35E85BF,
                0xACD32A370315AA5D },
            { "BSScript__Internal__CachedErrorMessageImpl__lambda_e3d1bf2621ac5329f03bbb9848b717cc__",
                RE::VTABLE::BSScript__Internal__CachedErrorMessageImpl__lambda_e3d1bf2621ac5329f03bbb9848b717cc__.data(),
                RE::VTABLE::BSScript__Internal__CachedErrorMessageImpl__lambda_e3d1bf2621ac5329f03bbb9848b717cc__.size(),
                false,
                false,
                0xAB00E9556C9D2C9E,
                0x452293A205DF219E },
            { "BSScript__Internal__CachedErrorMessageImpl__lambda_e6d1ae7c7baa74ed290d547203b24f00__",
                RE::VTABLE::BSScript__Internal__CachedErrorMessageImpl__lambda_e6d1ae7c7baa74ed290d547203b24f00__.data(),
                RE::VTABLE::BSScript__Internal__CachedErrorMessageImpl__lambda_e6d1ae7c7baa74ed290d547203b24f00__.size(),
                false,
                false,
                0x72B6774A0C8587F7,
                0xF34CE8E95E2017D9 },
            { "BSScript__Internal__CachedErrorMessageImpl__lambda_e98bd5f50e9a61af157ed4150886edae__",
                RE::VTABLE::BSScript__Internal__CachedErrorMessageImpl__lambda_e98bd5f50e9a61af157ed4150886edae__.data(),
                RE::VTABLE::BSScript__Internal__CachedErrorMessageImpl__lambda_e98bd5f50e9a61af157ed4150886edae__.size(),
                false,
                false,
                0x747D1B57936B9CE6,
                0x2C077E77A556321B },
            { "BSScript__Internal__CachedErrorMessageImpl__lambda_ebffc878c4deef7195ee3b50a670e44b__",
                RE::VTABLE::BSScript__Internal__CachedErrorMessageImpl__lambda_ebffc878c4deef7195ee3b50a670e44b__.data(),
                RE::VTABLE::BSScript__Internal__CachedErrorMessageImpl__lambda_ebffc878c4deef7195ee3b50a670e44b__.size(),
                false,
                false,
                0xA216E4EE22812547,
                0x1B1C5645CAA5D423 },
            { "BSScript__Internal__CachedErrorMessageImpl__lambda_f77429c7c2d3e5a37afa2175edab035c__",
                RE::VTABLE::BSScript__Internal__CachedErrorMessageImpl__lambda_f77429c7c2d3e5a37afa2175edab035c__.data(),
                RE::VTABLE::BSScript__Internal__CachedErrorMessageImpl__lambda_f77429c7c2d3e5a37afa2175edab035c__.size(),
                false,
                false,
                0x32DDF0A344805914,
                0x95114B2F2217D28C },
            { "BSScript__Internal__CachedErrorMessageImpl__lambda_f88c430aaf2fa77b1297bf2532682a21__",
                RE::VTABLE::BSScript__Internal__CachedErrorMessageImpl__lambda_f88c430aaf2fa77b1297bf2532682a21__.data(),
                RE::VTABLE::BSScript__Internal__CachedErrorMessageImpl__lambda_f88c430aaf2fa77b1297bf2532682a21__.size(),
                false,
                false,
                0x282312946C36EC48,
                0x352823385326D517 },
            { "BSScript__Internal__CachedErrorMessageImpl_std__function_void_BSFixedString___",
                RE::VTABLE::BSScript__Internal__CachedErrorMessageImpl_std__function_void_BSFixedString___.data(),
                RE::VTABLE::BSScript__Internal__CachedErrorMessageImpl_std__function_void_BSFixedString___.size(),
                false,
                false,
                0xCBCAE4B5C473C769,
                0xCBCAE4B5C473C769 },
            { "BSTEventSink_BSSysMonFrameCaptured_",
                RE::VTABLE::BSTEventSink_BSSysMonFrameCaptured_.data(),
                RE::VTABLE::BSTEventSink_BSSysMonFrameCaptured_.size(),
                false,
                false,
                0x0E0785D73A35DA5E,
                0x0E0785D73A35DA5E },
            { "BSTEventSink_GameActiveChangeEvent_",
                RE::VTABLE::BSTEventSink_GameActiveChangeEvent_.data(),
                RE::VTABLE::BSTEventSink_GameActiveChangeEvent_.size(),
                false,
                false,
                0x60E10EDAF95A7A63,
                0x60E10EDAF95A7A63 },
            { "BSTGlobalEvent__EventSource_GameActiveChangeEvent_",
                RE::VTABLE::BSTGlobalEvent__EventSource_GameActiveChangeEvent_.data(),
                RE::VTABLE::BSTGlobalEvent__EventSource_GameActiveChangeEvent_.size(),
                false,
                false,
                0x406095EAD3C5B6EA,
                0x406095EAD3C5B6EA },
            { "CleanupQueue___BaseObjectQueuePolicy_A0x02971ddc__FormPointerCleanupPolicy_DoNothingProcessPolicy_DoNothingPostCleanupPolicy_",
                RE::VTABLE::CleanupQueue___BaseObjectQueuePolicy_A0x02971ddc__FormPointerCleanupPolicy_DoNothingProcessPolicy_DoNothingPostCleanupPolicy_.data(),
                RE::VTABLE::CleanupQueue___BaseObjectQueuePolicy_A0x02971ddc__FormPointerCleanupPolicy_DoNothingProcessPolicy_DoNothingPostCleanupPolicy_.size(),
                false,
                true,
                0xA6D088935B0DB01B,
                0xA6D088935B0DB01B },
            { "CleanupQueue___MovieResourceQueuePolicy_A0x02971ddc__MovieResourceCleanupPolicy_DoNothingProcessPolicy_A0x02971ddc__QueuePostCleanupPolicy_",
                RE::VTABLE::CleanupQueue___MovieResourceQueuePolicy_A0x02971ddc__MovieResourceCleanupPolicy_DoNothingProcessPolicy_A0x02971ddc__QueuePostCleanupPolicy_.data(),
                RE::VTABLE::CleanupQueue___MovieResourceQueuePolicy_A0x02971ddc__MovieResourceCleanupPolicy_DoNothingProcessPolicy_A0x02971ddc__QueuePostCleanupPolicy_.size(),
                false,
                true,
                0x8840BA91522EAF45,
                0x8840BA91522EAF45 },
            { "CleanupQueue___MuzzleFlashQueuePolicy_A0x02971ddc__PointerCleanupPolicy_DoNothingProcessPolicy_DoNothingPostCleanupPolicy_",
                RE::VTABLE::CleanupQueue___MuzzleFlashQueuePolicy_A0x02971ddc__PointerCleanupPolicy_DoNothingProcessPolicy_DoNothingPostCleanupPolicy_.data(),
                RE::VTABLE::CleanupQueue___MuzzleFlashQueuePolicy_A0x02971ddc__PointerCleanupPolicy_DoNothingProcessPolicy_DoNothingPostCleanupPolicy_.size(),
                false,
                true,
                0xAC0BA2018ED2717A,
                0xAC0BA2018ED2717A },
            { "CleanupQueue___ReferenceQueuePolicy_A0x02971ddc__ReferenceHandleCleanupPolicy_A0x02971ddc__ReferenceHandleProcessPolicy_A0x02971ddc__QueuePostCleanupPolicy_",
                RE::VTABLE::
                    CleanupQueue___ReferenceQueuePolicy_A0x02971ddc__ReferenceHandleCleanupPolicy_A0x02971ddc__ReferenceHandleProcessPolicy_A0x02971ddc__QueuePostCleanupPolicy_
                        .data(),
                RE::VTABLE::
                    CleanupQueue___ReferenceQueuePolicy_A0x02971ddc__ReferenceHandleCleanupPolicy_A0x02971ddc__ReferenceHandleProcessPolicy_A0x02971ddc__QueuePostCleanupPolicy_
                        .size(),
                false,
                true,
                0xB17D2BCD12E8BCAC,
                0xB17D2BCD12E8BCAC },
            { "CleanupQueue___TempEffectQueuePolicy_DoNothingCleanupPolicy_A0x02971ddc__TempEffectProcessPolicy_DoNothingPostCleanupPolicy_",
                RE::VTABLE::CleanupQueue___TempEffectQueuePolicy_DoNothingCleanupPolicy_A0x02971ddc__TempEffectProcessPolicy_DoNothingPostCleanupPolicy_.data(),
                RE::VTABLE::CleanupQueue___TempEffectQueuePolicy_DoNothingCleanupPolicy_A0x02971ddc__TempEffectProcessPolicy_DoNothingPostCleanupPolicy_.size(),
                false,
                true,
                0xB36BD44529784506,
                0xB36BD44529784506 },
            { "ClientBIMetrics__HeartBeat__EventSink",
                RE::VTABLE::ClientBIMetrics__HeartBeat__EventSink.data(),
                RE::VTABLE::ClientBIMetrics__HeartBeat__EventSink.size(),
                false,
                false,
                0x184061F096C1BEEF,
                0x184061F096C1BEEF },
            { "ClientBIPrebuiltHTTPSPostPrivate__CurlHTTPSPost",
                RE::VTABLE::ClientBIPrebuiltHTTPSPostPrivate__CurlHTTPSPost.data(),
                RE::VTABLE::ClientBIPrebuiltHTTPSPostPrivate__CurlHTTPSPost.size(),
                false,
                false,
                0xF2A240006C375CB9,
                0xF2A240006C375CB9 },
            { "ConfirmResetCallback", RE::VTABLE::ConfirmResetCallback.data(), RE::VTABLE::ConfirmResetCallback.size(), false, false, 0xE0928691B0FADECC, 0xE0928691B0FADECC },
            { "DLCPurchased__OpenVisitCreationClubCallback",
                RE::VTABLE::DLCPurchased__OpenVisitCreationClubCallback.data(),
                RE::VTABLE::DLCPurchased__OpenVisitCreationClubCallback.size(),
                false,
                false,
                0xFC61B95509F6ED79,
                0xFC61B95509F6ED79 },
            { "DLCPurchased__PurchasedDLCDialogCallback",
                RE::VTABLE::DLCPurchased__PurchasedDLCDialogCallback.data(),
                RE::VTABLE::DLCPurchased__PurchasedDLCDialogCallback.size(),
                false,
                false,
                0xD0D707974D8AAE65,
                0xD0D707974D8AAE65 },
            { "DescriptionBox", RE::VTABLE::DescriptionBox.data(), RE::VTABLE::DescriptionBox.size(), false, false, 0x76EAAE6773F8FE36, 0x76EAAE6773F8FE36 },
            { "DownloadDataPrompt_Callback",
                RE::VTABLE::DownloadDataPrompt_Callback.data(),
                RE::VTABLE::DownloadDataPrompt_Callback.size(),
                false,
                false,
                0xD61F43D10B947B58,
                0xD61F43D10B947B58 },
            { "DownloadProgressBar", RE::VTABLE::DownloadProgressBar.data(), RE::VTABLE::DownloadProgressBar.size(), false, false, 0xC355C28AD1F91B5B, 0xC355C28AD1F91B5B },
            { "DownloadingPopUp", RE::VTABLE::DownloadingPopUp.data(), RE::VTABLE::DownloadingPopUp.size(), false, false, 0x393D526091E9854F, 0x393D526091E9854F },
            { "FilterSideBar", RE::VTABLE::FilterSideBar.data(), RE::VTABLE::FilterSideBar.size(), false, false, 0x6E4EFB8CF75CEA61, 0x6E4EFB8CF75CEA61 },
            { "Gallery_Entry", RE::VTABLE::Gallery_Entry.data(), RE::VTABLE::Gallery_Entry.size(), false, false, 0x92EFCDFE6D7C5ACE, 0x92EFCDFE6D7C5ACE },
            { "GameScript____LinkParentFunctor__lambda_279b752f9d28d4e31e0eea6cf2fb3408__",
                RE::VTABLE::GameScript____LinkParentFunctor__lambda_279b752f9d28d4e31e0eea6cf2fb3408__.data(),
                RE::VTABLE::GameScript____LinkParentFunctor__lambda_279b752f9d28d4e31e0eea6cf2fb3408__.size(),
                false,
                false,
                0xF346DE7E4253154E,
                0x78A7EFD30390A338 },
            { "GameScript____LinkParentFunctor__lambda_5cef17808974adc31a1f0250e5fe8bb9__",
                RE::VTABLE::GameScript____LinkParentFunctor__lambda_5cef17808974adc31a1f0250e5fe8bb9__.data(),
                RE::VTABLE::GameScript____LinkParentFunctor__lambda_5cef17808974adc31a1f0250e5fe8bb9__.size(),
                false,
                false,
                0x9DDEF51C57D21224,
                0xAC0C9ED1FCA67CA7 },
            { "GameScript____LinkParentFunctor__lambda_5f8657270c87ce67137a040a465f40f9__",
                RE::VTABLE::GameScript____LinkParentFunctor__lambda_5f8657270c87ce67137a040a465f40f9__.data(),
                RE::VTABLE::GameScript____LinkParentFunctor__lambda_5f8657270c87ce67137a040a465f40f9__.size(),
                false,
                false,
                0xA7F1FFD1F727ACCC,
                0xE77421C406B77A8E },
            { "GameScript____LinkParentFunctor__lambda_76eb11d40504f7df6a348f2fd406ace1__",
                RE::VTABLE::GameScript____LinkParentFunctor__lambda_76eb11d40504f7df6a348f2fd406ace1__.data(),
                RE::VTABLE::GameScript____LinkParentFunctor__lambda_76eb11d40504f7df6a348f2fd406ace1__.size(),
                false,
                false,
                0x8967CE48E29BEAE8,
                0x839F2CEC31EF6844 },
            { "ImageCreationThread", RE::VTABLE::ImageCreationThread.data(), RE::VTABLE::ImageCreationThread.size(), false, false, 0x50AF1F5D65194CCB, 0x50AF1F5D65194CCB },
            { "InfiniteList", RE::VTABLE::InfiniteList.data(), RE::VTABLE::InfiniteList.size(), false, false, 0x457E3C5D1F90B411, 0x457E3C5D1F90B411 },
            { "InstalledContent", RE::VTABLE::InstalledContent.data(), RE::VTABLE::InstalledContent.size(), false, false, 0x87C46164BD075296, 0x87C46164BD075296 },
            { "InterfacedClass", RE::VTABLE::InterfacedClass.data(), RE::VTABLE::InterfacedClass.size(), false, false, 0xEB868032F35D7664, 0xEB868032F35D7664 },
            { "LoadGameDifferentLoadOrderCallBack",
                RE::VTABLE::LoadGameDifferentLoadOrderCallBack.data(),
                RE::VTABLE::LoadGameDifferentLoadOrderCallBack.size(),
                false,
                false,
                0xB279D891A4B293EA,
                0xB279D891A4B293EA },
            { "LoadOrder", RE::VTABLE::LoadOrder.data(), RE::VTABLE::LoadOrder.size(), false, false, 0x7BCE6E9556A82BB3, 0x7BCE6E9556A82BB3 },
            { "LoadOrderArchive", RE::VTABLE::LoadOrderArchive.data(), RE::VTABLE::LoadOrderArchive.size(), false, false, 0xD755A4DF829C211B, 0xD755A4DF829C211B },
            { "LoadOrderBox", RE::VTABLE::LoadOrderBox.data(), RE::VTABLE::LoadOrderBox.size(), false, false, 0x82C5BBA456CFE18C, 0x82C5BBA456CFE18C },
            { "LoadOrderEntry", RE::VTABLE::LoadOrderEntry.data(), RE::VTABLE::LoadOrderEntry.size(), false, false, 0x3264FBCE609E63AD, 0x3264FBCE609E63AD },
            { "LoadOrderEntry_CC", RE::VTABLE::LoadOrderEntry_CC.data(), RE::VTABLE::LoadOrderEntry_CC.size(), false, false, 0xBD9EC7D01888A2DC, 0xBD9EC7D01888A2DC },
            { "LoadOrder_SSB", RE::VTABLE::LoadOrder_SSB.data(), RE::VTABLE::LoadOrder_SSB.size(), false, false, 0x32A1449A40546C68, 0x32A1449A40546C68 },
            { "LockFreeQueue_TextureCreator__createTask_",
                RE::VTABLE::LockFreeQueue_TextureCreator__createTask_.data(),
                RE::VTABLE::LockFreeQueue_TextureCreator__createTask_.size(),
                false,
                false,
                0x28B0D7379EAA653F,
                0x28B0D7379EAA653F },
            { "LoginMenu", RE::VTABLE::LoginMenu.data(), RE::VTABLE::LoginMenu.size(), false, false, 0x73A60BAEA92FD13D, 0x73A60BAEA92FD13D },
            { "LoginPortal__AsyncModRequest",
                RE::VTABLE::LoginPortal__AsyncModRequest.data(),
                RE::VTABLE::LoginPortal__AsyncModRequest.size(),
                false,
                false,
                0x82AB14E472D5947A,
                0x82AB14E472D5947A },
            { "LoginPortal__ErrorMessageCallback",
                RE::VTABLE::LoginPortal__ErrorMessageCallback.data(),
                RE::VTABLE::LoginPortal__ErrorMessageCallback.size(),
                false,
                false,
                0x5C0CD53E2489E5F9,
                0x5C0CD53E2489E5F9 },
            { "LoginPortal__GetIntRequest",
                RE::VTABLE::LoginPortal__GetIntRequest.data(),
                RE::VTABLE::LoginPortal__GetIntRequest.size(),
                false,
                false,
                0x8652A4F3DDC6BFFD,
                0x8652A4F3DDC6BFFD },
            { "LoginPortal__SavedGFxValueRequest",
                RE::VTABLE::LoginPortal__SavedGFxValueRequest.data(),
                RE::VTABLE::LoginPortal__SavedGFxValueRequest.size(),
                false,
                false,
                0x03B62A30C3F90DBB,
                0x03B62A30C3F90DBB },
            { "LoginPortal__StringStringRequest",
                RE::VTABLE::LoginPortal__StringStringRequest.data(),
                RE::VTABLE::LoginPortal__StringStringRequest.size(),
                false,
                false,
                0x6569046652985836,
                0x6569046652985836 },
            { "LoginPortal__serverStatus__ServerStatusDialogCallback",
                RE::VTABLE::LoginPortal__serverStatus__ServerStatusDialogCallback.data(),
                RE::VTABLE::LoginPortal__serverStatus__ServerStatusDialogCallback.size(),
                false,
                false,
                0x5FF8DC596BD8D798,
                0x5FF8DC596BD8D798 },
            { "MarketplaceBundleContent",
                RE::VTABLE::MarketplaceBundleContent.data(),
                RE::VTABLE::MarketplaceBundleContent.size(),
                false,
                false,
                0xCD55BDDAF5D4B405,
                0xCD55BDDAF5D4B405 },
            { "MarketplaceContent", RE::VTABLE::MarketplaceContent.data(), RE::VTABLE::MarketplaceContent.size(), false, false, 0x784A186F8749C62D, 0x784A186F8749C62D },
            { "MarketplaceContentCollection",
                RE::VTABLE::MarketplaceContentCollection.data(),
                RE::VTABLE::MarketplaceContentCollection.size(),
                false,
                false,
                0x04E1317B03324619,
                0x04E1317B03324619 },
            { "MarketplaceDataProducer",
                RE::VTABLE::MarketplaceDataProducer.data(),
                RE::VTABLE::MarketplaceDataProducer.size(),
                false,
                false,
                0x9E1B76B18505A5A2,
                0x9E1B76B18505A5A2 },
            { "MarketplaceGameState__gameActiveListener",
                RE::VTABLE::MarketplaceGameState__gameActiveListener.data(),
                RE::VTABLE::MarketplaceGameState__gameActiveListener.size(),
                false,
                false,
                0x8A8D2E1D0F885182,
                0x8A8D2E1D0F885182 },
            { "MarketplaceMenu", RE::VTABLE::MarketplaceMenu.data(), RE::VTABLE::MarketplaceMenu.size(), false, false, 0x27C1245CA8ECC09F, 0x27C1245CA8ECC09F },
            { "MarketplaceMenu__errorCallback",
                RE::VTABLE::MarketplaceMenu__errorCallback.data(),
                RE::VTABLE::MarketplaceMenu__errorCallback.size(),
                false,
                false,
                0x25EC2C4D89EFA0F5,
                0x25EC2C4D89EFA0F5 },
            { "MarketplaceMessages__OkMessageCallback",
                RE::VTABLE::MarketplaceMessages__OkMessageCallback.data(),
                RE::VTABLE::MarketplaceMessages__OkMessageCallback.size(),
                false,
                false,
                0xF3F49BF687AA258D,
                0xF3F49BF687AA258D },
            { "MarketplaceMessages__yesNoMessageCallback",
                RE::VTABLE::MarketplaceMessages__yesNoMessageCallback.data(),
                RE::VTABLE::MarketplaceMessages__yesNoMessageCallback.size(),
                false,
                false,
                0x4BE79188E3894877,
                0x4BE79188E3894877 },
            { "MissingContent", RE::VTABLE::MissingContent.data(), RE::VTABLE::MissingContent.size(), false, false, 0xB089ADB2EA381290, 0xB089ADB2EA381290 },
            { "ModManager__ErrorMessageCallback",
                RE::VTABLE::ModManager__ErrorMessageCallback.data(),
                RE::VTABLE::ModManager__ErrorMessageCallback.size(),
                false,
                false,
                0xFD522EFEFC13A289,
                0xFD522EFEFC13A289 },
            { "OfflineLoadOrder", RE::VTABLE::OfflineLoadOrder.data(), RE::VTABLE::OfflineLoadOrder.size(), false, false, 0x3788543AD993F2DC, 0x3788543AD993F2DC },
            { "Options", RE::VTABLE::Options.data(), RE::VTABLE::Options.size(), false, false, 0x20E6070F1AB9C28D, 0x20E6070F1AB9C28D },
            { "ReloadProgressBar", RE::VTABLE::ReloadProgressBar.data(), RE::VTABLE::ReloadProgressBar.size(), false, false, 0x41E2485F1080BA18, 0x41E2485F1080BA18 },
            { "Scaleform__DefaultAcquireInterface",
                RE::VTABLE::Scaleform__DefaultAcquireInterface.data(),
                RE::VTABLE::Scaleform__DefaultAcquireInterface.size(),
                false,
                false,
                0x19C99A1F3CA8C765,
                0x19C99A1F3CA8C765 },
            { "ScrollBar", RE::VTABLE::ScrollBar.data(), RE::VTABLE::ScrollBar.size(), false, false, 0x7164CBE0C74B5BE1, 0x7164CBE0C74B5BE1 },
            { "ScrollBar_Horizontal", RE::VTABLE::ScrollBar_Horizontal.data(), RE::VTABLE::ScrollBar_Horizontal.size(), false, false, 0xE1ACEAD5282345CE, 0xE1ACEAD5282345CE },
            { "SearchPage", RE::VTABLE::SearchPage.data(), RE::VTABLE::SearchPage.size(), false, false, 0x34D2236797B7A35A, 0x34D2236797B7A35A },
            { "SearchResultsPage", RE::VTABLE::SearchResultsPage.data(), RE::VTABLE::SearchResultsPage.size(), false, false, 0x434F898DF21EC332, 0x434F898DF21EC332 },
            { "SideBar", RE::VTABLE::SideBar.data(), RE::VTABLE::SideBar.size(), false, false, 0x6A9CDD091838AD5F, 0x6A9CDD091838AD5F },
            { "Sizing__mpBoxSizer", RE::VTABLE::Sizing__mpBoxSizer.data(), RE::VTABLE::Sizing__mpBoxSizer.size(), false, false, 0xD66DA9C6E60CAB6C, 0xD66DA9C6E60CAB6C },
            { "Sizing__mpButtonSizer", RE::VTABLE::Sizing__mpButtonSizer.data(), RE::VTABLE::Sizing__mpButtonSizer.size(), false, false, 0xC861925F3830D499, 0xC861925F3830D499 },
            { "Sizing__mpSizer", RE::VTABLE::Sizing__mpSizer.data(), RE::VTABLE::Sizing__mpSizer.size(), false, false, 0xA7B1F2AB84D07BFD, 0xA7B1F2AB84D07BFD },
            { "StartMenuBase__BNetParentalControlCallback",
                RE::VTABLE::StartMenuBase__BNetParentalControlCallback.data(),
                RE::VTABLE::StartMenuBase__BNetParentalControlCallback.size(),
                false,
                false,
                0x647DE730CAE424D0,
                0x647DE730CAE424D0 },
            { "StartMenuBase__noConnectionLoadOrder",
                RE::VTABLE::StartMenuBase__noConnectionLoadOrder.data(),
                RE::VTABLE::StartMenuBase__noConnectionLoadOrder.size(),
                false,
                false,
                0x9F5C4C893822DF77,
                0x9F5C4C893822DF77 },
            { "StorageSpaceBar", RE::VTABLE::StorageSpaceBar.data(), RE::VTABLE::StorageSpaceBar.size(), false, false, 0x48BF7F1E4FD68A7D, 0x48BF7F1E4FD68A7D },
            { "TagField", RE::VTABLE::TagField.data(), RE::VTABLE::TagField.size(), false, false, 0x51CF2B88643FACB5, 0x51CF2B88643FACB5 },
            { "UI_BarButton", RE::VTABLE::UI_BarButton.data(), RE::VTABLE::UI_BarButton.size(), false, false, 0x8FCC896CFD6D96B5, 0x8FCC896CFD6D96B5 },
            { "UI_Button3", RE::VTABLE::UI_Button3.data(), RE::VTABLE::UI_Button3.size(), false, false, 0xAAAEEF94BB7FBC69, 0xAAAEEF94BB7FBC69 },
            { "UI_Gallery", RE::VTABLE::UI_Gallery.data(), RE::VTABLE::UI_Gallery.size(), false, false, 0x453532A255F26D22, 0x453532A255F26D22 },
            { "UI_MarkdownText", RE::VTABLE::UI_MarkdownText.data(), RE::VTABLE::UI_MarkdownText.size(), false, false, 0x5E4ED2098108C3DE, 0x5E4ED2098108C3DE },
            { "UI_ScrollingBannerList",
                RE::VTABLE::UI_ScrollingBannerList.data(),
                RE::VTABLE::UI_ScrollingBannerList.size(),
                false,
                false,
                0x40FA390FE9C98841,
                0x40FA390FE9C98841 },
            { "UI_ScrollingList", RE::VTABLE::UI_ScrollingList.data(), RE::VTABLE::UI_ScrollingList.size(), false, false, 0x5697BF48C5331C1B, 0x5697BF48C5331C1B },
            { "UI_Text", RE::VTABLE::UI_Text.data(), RE::VTABLE::UI_Text.size(), false, false, 0xF3D2D73354353003, 0xF3D2D73354353003 },
            { "UI_Text2", RE::VTABLE::UI_Text2.data(), RE::VTABLE::UI_Text2.size(), false, false, 0x3D46C93A32106F53, 0x3D46C93A32106F53 },
            { "UI_Text3", RE::VTABLE::UI_Text3.data(), RE::VTABLE::UI_Text3.size(), false, false, 0x32E9CE3A2BB602A8, 0x32E9CE3A2BB602A8 },
            { "UI_bannerEntry", RE::VTABLE::UI_bannerEntry.data(), RE::VTABLE::UI_bannerEntry.size(), false, false, 0x2A20A0649939AAEA, 0x2A20A0649939AAEA },
            { "UI_bar", RE::VTABLE::UI_bar.data(), RE::VTABLE::UI_bar.size(), false, false, 0xEC7AFB3A7865C101, 0xEC7AFB3A7865C101 },
            { "UI_bottomBar", RE::VTABLE::UI_bottomBar.data(), RE::VTABLE::UI_bottomBar.size(), false, false, 0x488AF5F177796C98, 0x488AF5F177796C98 },
            { "UI_button2", RE::VTABLE::UI_button2.data(), RE::VTABLE::UI_button2.size(), false, false, 0xB07BF6D08975E89E, 0xB07BF6D08975E89E },
            { "UI_detailsPage", RE::VTABLE::UI_detailsPage.data(), RE::VTABLE::UI_detailsPage.size(), false, false, 0x47A02D09A03397F9, 0x47A02D09A03397F9 },
            { "UI_detailsPage__OnSale",
                RE::VTABLE::UI_detailsPage__OnSale.data(),
                RE::VTABLE::UI_detailsPage__OnSale.size(),
                false,
                false,
                0xB9B2768091E4BAC5,
                0xB9B2768091E4BAC5 },
            { "UI_element", RE::VTABLE::UI_element.data(), RE::VTABLE::UI_element.size(), false, false, 0x3CB7CBC686159934, 0x3CB7CBC686159934 },
            { "UI_element2", RE::VTABLE::UI_element2.data(), RE::VTABLE::UI_element2.size(), false, false, 0xB3741C54F50323E2, 0xB3741C54F50323E2 },
            { "UI_homePage", RE::VTABLE::UI_homePage.data(), RE::VTABLE::UI_homePage.size(), false, false, 0x60C4EC2B6164AF50, 0x60C4EC2B6164AF50 },
            { "UI_image", RE::VTABLE::UI_image.data(), RE::VTABLE::UI_image.size(), false, false, 0x3A6F47F81513FAF1, 0x3A6F47F81513FAF1 },
            { "UI_image2", RE::VTABLE::UI_image2.data(), RE::VTABLE::UI_image2.size(), false, false, 0xE41AC18B8AD25269, 0xE41AC18B8AD25269 },
            { "UI_image3", RE::VTABLE::UI_image3.data(), RE::VTABLE::UI_image3.size(), false, false, 0xDD24468B875BE83E, 0xDD24468B875BE83E },
            { "UI_listEntry", RE::VTABLE::UI_listEntry.data(), RE::VTABLE::UI_listEntry.size(), false, false, 0xBDB3EEBB852D2CD8, 0xBDB3EEBB852D2CD8 },
            { "UI_listEntry__OnSale", RE::VTABLE::UI_listEntry__OnSale.data(), RE::VTABLE::UI_listEntry__OnSale.size(), false, false, 0x25F0D595E050026C, 0x25F0D595E050026C },
            { "UI_page", RE::VTABLE::UI_page.data(), RE::VTABLE::UI_page.size(), false, false, 0x3C740A48A849F0BF, 0x3C740A48A849F0BF },
            { "UI_tag", RE::VTABLE::UI_tag.data(), RE::VTABLE::UI_tag.size(), false, false, 0x6C5A4FE75516D524, 0x6C5A4FE75516D524 },
            { "UI_topBar", RE::VTABLE::UI_topBar.data(), RE::VTABLE::UI_topBar.size(), false, false, 0xE9857D39C690ADB0, 0xE9857D39C690ADB0 },
            { "ViewAllEntry", RE::VTABLE::ViewAllEntry.data(), RE::VTABLE::ViewAllEntry.size(), false, false, 0x46D44C71A469540D, 0x46D44C71A469540D },
            { "__CreationsDownloadFailedCallback",
                RE::VTABLE::__CreationsDownloadFailedCallback.data(),
                RE::VTABLE::__CreationsDownloadFailedCallback.size(),
                false,
                false,
                0xCA94057A439AD958,
                0xCA94057A439AD958 },
            { "__LoadGameInactiveContentCallBack",
                RE::VTABLE::__LoadGameInactiveContentCallBack.data(),
                RE::VTABLE::__LoadGameInactiveContentCallBack.size(),
                false,
                false,
                0x0110A7C209B029C9,
                0x0110A7C209B029C9 },
            { "__LoadGameMissingContentDownloadCallBack",
                RE::VTABLE::__LoadGameMissingContentDownloadCallBack.data(),
                RE::VTABLE::__LoadGameMissingContentDownloadCallBack.size(),
                false,
                false,
                0x3FEC026FCD888CF8,
                0x3FEC026FCD888CF8 },
            { "__LoadGameUnrecognizedContentCallBack",
                RE::VTABLE::__LoadGameUnrecognizedContentCallBack.data(),
                RE::VTABLE::__LoadGameUnrecognizedContentCallBack.size(),
                false,
                false,
                0xCBD165E8A5459EE7,
                0xCBD165E8A5459EE7 },
            { "allCreationsDownloadedCallback",
                RE::VTABLE::allCreationsDownloadedCallback.data(),
                RE::VTABLE::allCreationsDownloadedCallback.size(),
                false,
                false,
                0xD4A89CCD064763A5,
                0xD4A89CCD064763A5 },
            { "bnet__Callback_bnet__Telemetry__EventResponse_bnet__HttpResponseInfo_",
                RE::VTABLE::bnet__Callback_bnet__Telemetry__EventResponse_bnet__HttpResponseInfo_.data(),
                RE::VTABLE::bnet__Callback_bnet__Telemetry__EventResponse_bnet__HttpResponseInfo_.size(),
                false,
                false,
                0xFD8339EF114F1467,
                0xFD8339EF114F1467 },
            { "bnet__Callback_bnet__UniquePtr_bnet__Mods__Bundle__bnet__HttpResponseInfo_",
                RE::VTABLE::bnet__Callback_bnet__UniquePtr_bnet__Mods__Bundle__bnet__HttpResponseInfo_.data(),
                RE::VTABLE::bnet__Callback_bnet__UniquePtr_bnet__Mods__Bundle__bnet__HttpResponseInfo_.size(),
                false,
                false,
                0xE406D350CA00192E,
                0xE406D350CA00192E },
            { "bnet__Callback_bnet__UniquePtr_bnet__Mods__Collection__bnet__HttpResponseInfo_",
                RE::VTABLE::bnet__Callback_bnet__UniquePtr_bnet__Mods__Collection__bnet__HttpResponseInfo_.data(),
                RE::VTABLE::bnet__Callback_bnet__UniquePtr_bnet__Mods__Collection__bnet__HttpResponseInfo_.size(),
                false,
                false,
                0x615255F1CC29901A,
                0x615255F1CC29901A },
            { "bnet__Callback_bnet__UniquePtr_bnet__Mods__Content__bnet__HttpResponseInfo_",
                RE::VTABLE::bnet__Callback_bnet__UniquePtr_bnet__Mods__Content__bnet__HttpResponseInfo_.data(),
                RE::VTABLE::bnet__Callback_bnet__UniquePtr_bnet__Mods__Content__bnet__HttpResponseInfo_.size(),
                false,
                false,
                0x2F74E81CBC5DEAB9,
                0x2F74E81CBC5DEAB9 },
            { "bnet__Callback_bnet__UniquePtr_bnet__Mods__GetCuratedListResponse__bnet__HttpResponseInfo_",
                RE::VTABLE::bnet__Callback_bnet__UniquePtr_bnet__Mods__GetCuratedListResponse__bnet__HttpResponseInfo_.data(),
                RE::VTABLE::bnet__Callback_bnet__UniquePtr_bnet__Mods__GetCuratedListResponse__bnet__HttpResponseInfo_.size(),
                false,
                false,
                0x349F4D2DD5D2D67B,
                0x349F4D2DD5D2D67B },
            { "bnet__Callback_bnet__UniquePtr_bnet__Mods__ListBundlesResponse__bnet__HttpResponseInfo_",
                RE::VTABLE::bnet__Callback_bnet__UniquePtr_bnet__Mods__ListBundlesResponse__bnet__HttpResponseInfo_.data(),
                RE::VTABLE::bnet__Callback_bnet__UniquePtr_bnet__Mods__ListBundlesResponse__bnet__HttpResponseInfo_.size(),
                false,
                false,
                0x656A5C574F8862E2,
                0x656A5C574F8862E2 },
            { "bnet__Callback_bnet__UniquePtr_bnet__Mods__ListCategoriesResponse__bnet__HttpResponseInfo_",
                RE::VTABLE::bnet__Callback_bnet__UniquePtr_bnet__Mods__ListCategoriesResponse__bnet__HttpResponseInfo_.data(),
                RE::VTABLE::bnet__Callback_bnet__UniquePtr_bnet__Mods__ListCategoriesResponse__bnet__HttpResponseInfo_.size(),
                false,
                false,
                0x25DF142C8AB4DCD1,
                0x25DF142C8AB4DCD1 },
            { "bnet__Callback_bnet__UniquePtr_bnet__Mods__ListCollectionResponse__bnet__HttpResponseInfo_",
                RE::VTABLE::bnet__Callback_bnet__UniquePtr_bnet__Mods__ListCollectionResponse__bnet__HttpResponseInfo_.data(),
                RE::VTABLE::bnet__Callback_bnet__UniquePtr_bnet__Mods__ListCollectionResponse__bnet__HttpResponseInfo_.size(),
                false,
                false,
                0x57AE32E6690B07A5,
                0x57AE32E6690B07A5 },
            { "bnet__Callback_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_",
                RE::VTABLE::bnet__Callback_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_.data(),
                RE::VTABLE::bnet__Callback_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_.size(),
                false,
                false,
                0xFC7C37EEB0E0C272,
                0xFC7C37EEB0E0C272 },
            { "bnet__Callback_bnet__UniquePtr_bnet__Mods__MultipartUploadSession__bnet__HttpResponseInfo_",
                RE::VTABLE::bnet__Callback_bnet__UniquePtr_bnet__Mods__MultipartUploadSession__bnet__HttpResponseInfo_.data(),
                RE::VTABLE::bnet__Callback_bnet__UniquePtr_bnet__Mods__MultipartUploadSession__bnet__HttpResponseInfo_.size(),
                false,
                false,
                0xE02AB7A5778BEF19,
                0xE02AB7A5778BEF19 },
            { "bnet__Callback_bnet__UniquePtr_bnet__Mods__ReleaseNote__bnet__HttpResponseInfo_",
                RE::VTABLE::bnet__Callback_bnet__UniquePtr_bnet__Mods__ReleaseNote__bnet__HttpResponseInfo_.data(),
                RE::VTABLE::bnet__Callback_bnet__UniquePtr_bnet__Mods__ReleaseNote__bnet__HttpResponseInfo_.size(),
                false,
                false,
                0x229E5BFF1E5647D1,
                0x229E5BFF1E5647D1 },
            { "bnet__Callback_bnet__UniquePtr_bnet__Mods__SearchCuratedListsResponse__bnet__HttpResponseInfo_",
                RE::VTABLE::bnet__Callback_bnet__UniquePtr_bnet__Mods__SearchCuratedListsResponse__bnet__HttpResponseInfo_.data(),
                RE::VTABLE::bnet__Callback_bnet__UniquePtr_bnet__Mods__SearchCuratedListsResponse__bnet__HttpResponseInfo_.size(),
                false,
                false,
                0xA6D0E79D5BCF27A2,
                0xA6D0E79D5BCF27A2 },
            { "bnet__Callback_bnet__UniquePtr_bnet__Wallet__PurchasePreviewResult__bnet__HttpResponseInfo_",
                RE::VTABLE::bnet__Callback_bnet__UniquePtr_bnet__Wallet__PurchasePreviewResult__bnet__HttpResponseInfo_.data(),
                RE::VTABLE::bnet__Callback_bnet__UniquePtr_bnet__Wallet__PurchasePreviewResult__bnet__HttpResponseInfo_.size(),
                false,
                false,
                0xF90E6CE1C8FC90DC,
                0xF90E6CE1C8FC90DC },
            { "bnet__Callback_bnet__UniquePtr_bnet__impl__FixedVector_bnet__Legal__DocumentResult_5_1_1_bnet__impl__StdAllocator_bnet__Legal__DocumentResult____bnet__Legal__"
              "AcceptDocumentsStatus_",
                RE::VTABLE::
                    bnet__Callback_bnet__UniquePtr_bnet__impl__FixedVector_bnet__Legal__DocumentResult_5_1_1_bnet__impl__StdAllocator_bnet__Legal__DocumentResult____bnet__Legal__AcceptDocumentsStatus_
                        .data(),
                RE::VTABLE::
                    bnet__Callback_bnet__UniquePtr_bnet__impl__FixedVector_bnet__Legal__DocumentResult_5_1_1_bnet__impl__StdAllocator_bnet__Legal__DocumentResult____bnet__Legal__AcceptDocumentsStatus_
                        .size(),
                false,
                false,
                0xDFAD3A5A7DB180C9,
                0xDFAD3A5A7DB180C9 },
            { "bnet__Callback_bnet__UniquePtr_bnet__impl__FixedVector_bnet__Legal__Document_5_1_1_bnet__impl__StdAllocator_bnet__Legal__Document____bnet__HttpResponseInfo_",
                RE::VTABLE::
                    bnet__Callback_bnet__UniquePtr_bnet__impl__FixedVector_bnet__Legal__Document_5_1_1_bnet__impl__StdAllocator_bnet__Legal__Document____bnet__HttpResponseInfo_
                        .data(),
                RE::VTABLE::
                    bnet__Callback_bnet__UniquePtr_bnet__impl__FixedVector_bnet__Legal__Document_5_1_1_bnet__impl__StdAllocator_bnet__Legal__Document____bnet__HttpResponseInfo_
                        .size(),
                false,
                false,
                0xF785D61C78FC75B7,
                0xF785D61C78FC75B7 },
            { "bnet__Callback_bnet__impl__FixedString_2048_1_1_bnet__impl__StdAllocator_char___bnet__HttpResponseInfo_",
                RE::VTABLE::bnet__Callback_bnet__impl__FixedString_2048_1_1_bnet__impl__StdAllocator_char___bnet__HttpResponseInfo_.data(),
                RE::VTABLE::bnet__Callback_bnet__impl__FixedString_2048_1_1_bnet__impl__StdAllocator_char___bnet__HttpResponseInfo_.size(),
                false,
                false,
                0x1D9C35802B6D482E,
                0x1D9C35802B6D482E },
            { "bnet__Callback_std__shared_ptr_bnet__ChunkUploadedResult__bnet__HttpResponseInfo_",
                RE::VTABLE::bnet__Callback_std__shared_ptr_bnet__ChunkUploadedResult__bnet__HttpResponseInfo_.data(),
                RE::VTABLE::bnet__Callback_std__shared_ptr_bnet__ChunkUploadedResult__bnet__HttpResponseInfo_.size(),
                false,
                false,
                0x207D8B3E238513CD,
                0x207D8B3E238513CD },
            { "bnet__Mods__BaseUpdatePreferenceInfo",
                RE::VTABLE::bnet__Mods__BaseUpdatePreferenceInfo.data(),
                RE::VTABLE::bnet__Mods__BaseUpdatePreferenceInfo.size(),
                false,
                false,
                0xC9D2978A60868C77,
                0xC9D2978A60868C77 },
            { "bnet__Mods__UpdateContentPreferenceInfo",
                RE::VTABLE::bnet__Mods__UpdateContentPreferenceInfo.data(),
                RE::VTABLE::bnet__Mods__UpdateContentPreferenceInfo.size(),
                false,
                false,
                0xACE80F3761B05CC9,
                0xACE80F3761B05CC9 },
            { "bnet__detail__CallbackImpl_1_bnet__Telemetry__EventResponse_bnet__HttpResponseInfo_",
                RE::VTABLE::bnet__detail__CallbackImpl_1_bnet__Telemetry__EventResponse_bnet__HttpResponseInfo_.data(),
                RE::VTABLE::bnet__detail__CallbackImpl_1_bnet__Telemetry__EventResponse_bnet__HttpResponseInfo_.size(),
                false,
                false,
                0x2920924E4E72CE7C,
                0x2920924E4E72CE7C },
            { "bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__Mods__Bundle__bnet__HttpResponseInfo_",
                RE::VTABLE::bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__Mods__Bundle__bnet__HttpResponseInfo_.data(),
                RE::VTABLE::bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__Mods__Bundle__bnet__HttpResponseInfo_.size(),
                false,
                false,
                0x5442357E083A8CCB,
                0x5442357E083A8CCB },
            { "bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__Mods__Collection__bnet__HttpResponseInfo_",
                RE::VTABLE::bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__Mods__Collection__bnet__HttpResponseInfo_.data(),
                RE::VTABLE::bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__Mods__Collection__bnet__HttpResponseInfo_.size(),
                false,
                false,
                0xFA42F8EDED58B00F,
                0xFA42F8EDED58B00F },
            { "bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__Mods__Content__bnet__HttpResponseInfo_",
                RE::VTABLE::bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__Mods__Content__bnet__HttpResponseInfo_.data(),
                RE::VTABLE::bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__Mods__Content__bnet__HttpResponseInfo_.size(),
                false,
                false,
                0xA2992618B5C8B352,
                0xA2992618B5C8B352 },
            { "bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__Mods__GetCuratedListResponse__bnet__HttpResponseInfo_",
                RE::VTABLE::bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__Mods__GetCuratedListResponse__bnet__HttpResponseInfo_.data(),
                RE::VTABLE::bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__Mods__GetCuratedListResponse__bnet__HttpResponseInfo_.size(),
                false,
                false,
                0x7713670FF002D4B0,
                0x7713670FF002D4B0 },
            { "bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__Mods__ListBundlesResponse__bnet__HttpResponseInfo_",
                RE::VTABLE::bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__Mods__ListBundlesResponse__bnet__HttpResponseInfo_.data(),
                RE::VTABLE::bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__Mods__ListBundlesResponse__bnet__HttpResponseInfo_.size(),
                false,
                false,
                0xF40E74415678DF9F,
                0xF40E74415678DF9F },
            { "bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__Mods__ListCategoriesResponse__bnet__HttpResponseInfo_",
                RE::VTABLE::bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__Mods__ListCategoriesResponse__bnet__HttpResponseInfo_.data(),
                RE::VTABLE::bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__Mods__ListCategoriesResponse__bnet__HttpResponseInfo_.size(),
                false,
                false,
                0xD71C2183D3E2C6CA,
                0xD71C2183D3E2C6CA },
            { "bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__Mods__ListCollectionResponse__bnet__HttpResponseInfo_",
                RE::VTABLE::bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__Mods__ListCollectionResponse__bnet__HttpResponseInfo_.data(),
                RE::VTABLE::bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__Mods__ListCollectionResponse__bnet__HttpResponseInfo_.size(),
                false,
                false,
                0x91D306978BED9E16,
                0x91D306978BED9E16 },
            { "bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_",
                RE::VTABLE::bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_.data(),
                RE::VTABLE::bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_.size(),
                false,
                false,
                0x0F54EC861EB101A7,
                0x0F54EC861EB101A7 },
            { "bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__Mods__MultipartUploadSession__bnet__HttpResponseInfo_",
                RE::VTABLE::bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__Mods__MultipartUploadSession__bnet__HttpResponseInfo_.data(),
                RE::VTABLE::bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__Mods__MultipartUploadSession__bnet__HttpResponseInfo_.size(),
                false,
                false,
                0xC568A6440AC478EA,
                0xC568A6440AC478EA },
            { "bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__Mods__ReleaseNote__bnet__HttpResponseInfo_",
                RE::VTABLE::bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__Mods__ReleaseNote__bnet__HttpResponseInfo_.data(),
                RE::VTABLE::bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__Mods__ReleaseNote__bnet__HttpResponseInfo_.size(),
                false,
                false,
                0x21C3AC82F8C5FB2A,
                0x21C3AC82F8C5FB2A },
            { "bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__Mods__SearchCuratedListsResponse__bnet__HttpResponseInfo_",
                RE::VTABLE::bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__Mods__SearchCuratedListsResponse__bnet__HttpResponseInfo_.data(),
                RE::VTABLE::bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__Mods__SearchCuratedListsResponse__bnet__HttpResponseInfo_.size(),
                false,
                false,
                0x278E5C91DE278E77,
                0x278E5C91DE278E77 },
            { "bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__Wallet__PurchasePreviewResult__bnet__HttpResponseInfo_",
                RE::VTABLE::bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__Wallet__PurchasePreviewResult__bnet__HttpResponseInfo_.data(),
                RE::VTABLE::bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__Wallet__PurchasePreviewResult__bnet__HttpResponseInfo_.size(),
                false,
                false,
                0xA1A214439B5D3EC5,
                0xA1A214439B5D3EC5 },
            { "bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__impl__FixedVector_bnet__Legal__DocumentResult_5_1_1_bnet__impl__StdAllocator_bnet__Legal__DocumentResult____bnet_"
              "_Legal__AcceptDocumentsStatus_",
                RE::VTABLE::
                    bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__impl__FixedVector_bnet__Legal__DocumentResult_5_1_1_bnet__impl__StdAllocator_bnet__Legal__DocumentResult____bnet__Legal__AcceptDocumentsStatus_
                        .data(),
                RE::VTABLE::
                    bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__impl__FixedVector_bnet__Legal__DocumentResult_5_1_1_bnet__impl__StdAllocator_bnet__Legal__DocumentResult____bnet__Legal__AcceptDocumentsStatus_
                        .size(),
                false,
                false,
                0x322DD3311DF8DD42,
                0x322DD3311DF8DD42 },
            { "bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__impl__FixedVector_bnet__Legal__Document_5_1_1_bnet__impl__StdAllocator_bnet__Legal__Document____bnet__"
              "HttpResponseInfo_",
                RE::VTABLE::
                    bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__impl__FixedVector_bnet__Legal__Document_5_1_1_bnet__impl__StdAllocator_bnet__Legal__Document____bnet__HttpResponseInfo_
                        .data(),
                RE::VTABLE::
                    bnet__detail__CallbackImpl_1_bnet__UniquePtr_bnet__impl__FixedVector_bnet__Legal__Document_5_1_1_bnet__impl__StdAllocator_bnet__Legal__Document____bnet__HttpResponseInfo_
                        .size(),
                false,
                false,
                0x64C383011BD3C8C4,
                0x64C383011BD3C8C4 },
            { "bnet__detail__CallbackImpl_1_bnet__impl__FixedString_2048_1_1_bnet__impl__StdAllocator_char___bnet__HttpResponseInfo_",
                RE::VTABLE::bnet__detail__CallbackImpl_1_bnet__impl__FixedString_2048_1_1_bnet__impl__StdAllocator_char___bnet__HttpResponseInfo_.data(),
                RE::VTABLE::bnet__detail__CallbackImpl_1_bnet__impl__FixedString_2048_1_1_bnet__impl__StdAllocator_char___bnet__HttpResponseInfo_.size(),
                false,
                false,
                0x4A7CB911B9877E93,
                0x4A7CB911B9877E93 },
            { "bnet__detail__CallbackImpl_1_std__shared_ptr_bnet__ChunkUploadedResult__bnet__HttpResponseInfo_",
                RE::VTABLE::bnet__detail__CallbackImpl_1_std__shared_ptr_bnet__ChunkUploadedResult__bnet__HttpResponseInfo_.data(),
                RE::VTABLE::bnet__detail__CallbackImpl_1_std__shared_ptr_bnet__ChunkUploadedResult__bnet__HttpResponseInfo_.size(),
                false,
                false,
                0x4C1B0FADC62F7316,
                0x4C1B0FADC62F7316 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__Mods__VerifiedCreatorCheckResponse_bnet__HttpResponseInfo_____"
              "CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__Mods__VerifiedCreatorCheckResponse_bnet__"
              "HttpResponseInfo_____ICopyableCallable__lambda_b7438afc9891b435608fdff844ca8d0f__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__Mods__VerifiedCreatorCheckResponse_bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__Mods__VerifiedCreatorCheckResponse_bnet__HttpResponseInfo_____ICopyableCallable__lambda_b7438afc9891b435608fdff844ca8d0f__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__Mods__VerifiedCreatorCheckResponse_bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__Mods__VerifiedCreatorCheckResponse_bnet__HttpResponseInfo_____ICopyableCallable__lambda_b7438afc9891b435608fdff844ca8d0f__
                        .size(),
                false,
                false,
                0x332F43B519709B1A,
                0x332F43B519709B1A },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__Mods__VerifiedCreatorCheckResponse_bnet__HttpResponseInfo_____"
              "CopyableCallable__lambda_b7438afc9891b435608fdff844ca8d0f__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__Mods__VerifiedCreatorCheckResponse_bnet__HttpResponseInfo_____CopyableCallable__lambda_b7438afc9891b435608fdff844ca8d0f__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__Mods__VerifiedCreatorCheckResponse_bnet__HttpResponseInfo_____CopyableCallable__lambda_b7438afc9891b435608fdff844ca8d0f__
                        .size(),
                false,
                false,
                0x30BD67433FD6979B,
                0x30BD67433FD6979B },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__Telemetry__EventResponse_bnet__HttpResponseInfo_____"
              "CopyableCallable__lambda_0dc2ff89bd48c41169ed35a2de49fa79__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__Telemetry__EventResponse_bnet__HttpResponseInfo_____CopyableCallable__lambda_0dc2ff89bd48c41169ed35a2de49fa79__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__Telemetry__EventResponse_bnet__HttpResponseInfo_____CopyableCallable__lambda_0dc2ff89bd48c41169ed35a2de49fa79__
                        .size(),
                false,
                false,
                0x01CFEB7A3F0CBB05,
                0x01CFEB7A3F0CBB05 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__"
              "AuthenticationStatus_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__"
              "AuthResult__bnet__Account__AuthenticationStatus_____ICopyableCallable__lambda_2c5748c935754bdb9b69cf8d6cec8b19__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__AuthenticationStatus_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__AuthenticationStatus_____ICopyableCallable__lambda_2c5748c935754bdb9b69cf8d6cec8b19__
                        .data(),
                RE::VTABLE::bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__AuthenticationStatus_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__AuthenticationStatus_____ICopyableCallable__lambda_2c5748c935754bdb9b69cf8d6cec8b19__
                    .size(),
                false,
                false,
                0x6AB011463D5426D4,
                0x6AB011463D5426D4 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__"
              "AuthenticationStatus_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__"
              "AuthResult__bnet__Account__AuthenticationStatus_____ICopyableCallable__lambda_99cd8ed2a5931c49fdda6baa06069463__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__AuthenticationStatus_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__AuthenticationStatus_____ICopyableCallable__lambda_99cd8ed2a5931c49fdda6baa06069463__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__AuthenticationStatus_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__AuthenticationStatus_____ICopyableCallable__lambda_99cd8ed2a5931c49fdda6baa06069463__
                        .size(),
                false,
                false,
                0xFC2E946842733665,
                0xFC2E946842733665 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__"
              "AuthenticationStatus_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__"
              "AuthResult__bnet__Account__AuthenticationStatus_____ICopyableCallable__lambda_a0cf8dad50b551c7665f8c6f33b31101__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__AuthenticationStatus_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__AuthenticationStatus_____ICopyableCallable__lambda_a0cf8dad50b551c7665f8c6f33b31101__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__AuthenticationStatus_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__AuthenticationStatus_____ICopyableCallable__lambda_a0cf8dad50b551c7665f8c6f33b31101__
                        .size(),
                false,
                false,
                0xB1B2225DDA1409FC,
                0xB1B2225DDA1409FC },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__"
              "AuthenticationStatus_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__"
              "AuthResult__bnet__Account__AuthenticationStatus_____ICopyableCallable__lambda_bbab24e549c70d90efeeb8a435ca630b__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__AuthenticationStatus_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__AuthenticationStatus_____ICopyableCallable__lambda_bbab24e549c70d90efeeb8a435ca630b__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__AuthenticationStatus_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__AuthenticationStatus_____ICopyableCallable__lambda_bbab24e549c70d90efeeb8a435ca630b__
                        .size(),
                false,
                false,
                0x5AACDD72F9665E11,
                0x5AACDD72F9665E11 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__"
              "AuthenticationStatus_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__"
              "AuthResult__bnet__Account__AuthenticationStatus_____ICopyableCallable__lambda_bf57de08030461cabecb2835eacd9fa0__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__AuthenticationStatus_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__AuthenticationStatus_____ICopyableCallable__lambda_bf57de08030461cabecb2835eacd9fa0__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__AuthenticationStatus_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__AuthenticationStatus_____ICopyableCallable__lambda_bf57de08030461cabecb2835eacd9fa0__
                        .size(),
                false,
                false,
                0x34646374C3AE0C53,
                0x34646374C3AE0C53 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__"
              "AuthenticationStatus_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__"
              "AuthResult__bnet__Account__AuthenticationStatus_____ICopyableCallable__lambda_ca68e6a4c2b7b73c91fea0ba7d9b5bc6__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__AuthenticationStatus_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__AuthenticationStatus_____ICopyableCallable__lambda_ca68e6a4c2b7b73c91fea0ba7d9b5bc6__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__AuthenticationStatus_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__AuthenticationStatus_____ICopyableCallable__lambda_ca68e6a4c2b7b73c91fea0ba7d9b5bc6__
                        .size(),
                false,
                false,
                0xB9270D2ABD06A53F,
                0xB9270D2ABD06A53F },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__"
              "AuthenticationStatus_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__"
              "AuthResult__bnet__Account__AuthenticationStatus_____ICopyableCallable__lambda_e0bfa2c8927732c4e281d2649add3849__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__AuthenticationStatus_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__AuthenticationStatus_____ICopyableCallable__lambda_e0bfa2c8927732c4e281d2649add3849__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__AuthenticationStatus_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__AuthenticationStatus_____ICopyableCallable__lambda_e0bfa2c8927732c4e281d2649add3849__
                        .size(),
                false,
                false,
                0x30828E0FDA72FA55,
                0x30828E0FDA72FA55 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__"
              "AuthenticationStatus_____CopyableCallable__lambda_2c5748c935754bdb9b69cf8d6cec8b19__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__AuthenticationStatus_____CopyableCallable__lambda_2c5748c935754bdb9b69cf8d6cec8b19__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__AuthenticationStatus_____CopyableCallable__lambda_2c5748c935754bdb9b69cf8d6cec8b19__
                        .size(),
                false,
                false,
                0xE93C4524DB0C2D67,
                0xE93C4524DB0C2D67 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__"
              "AuthenticationStatus_____CopyableCallable__lambda_99cd8ed2a5931c49fdda6baa06069463__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__AuthenticationStatus_____CopyableCallable__lambda_99cd8ed2a5931c49fdda6baa06069463__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__AuthenticationStatus_____CopyableCallable__lambda_99cd8ed2a5931c49fdda6baa06069463__
                        .size(),
                false,
                false,
                0x24D9A8EDC1621902,
                0x24D9A8EDC1621902 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__"
              "AuthenticationStatus_____CopyableCallable__lambda_a0cf8dad50b551c7665f8c6f33b31101__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__AuthenticationStatus_____CopyableCallable__lambda_a0cf8dad50b551c7665f8c6f33b31101__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__AuthenticationStatus_____CopyableCallable__lambda_a0cf8dad50b551c7665f8c6f33b31101__
                        .size(),
                false,
                false,
                0x8290AC0D3D8B7987,
                0x8290AC0D3D8B7987 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__"
              "AuthenticationStatus_____CopyableCallable__lambda_bbab24e549c70d90efeeb8a435ca630b__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__AuthenticationStatus_____CopyableCallable__lambda_bbab24e549c70d90efeeb8a435ca630b__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__AuthenticationStatus_____CopyableCallable__lambda_bbab24e549c70d90efeeb8a435ca630b__
                        .size(),
                false,
                false,
                0x197F50B55E4D985A,
                0x197F50B55E4D985A },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__"
              "AuthenticationStatus_____CopyableCallable__lambda_bf57de08030461cabecb2835eacd9fa0__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__AuthenticationStatus_____CopyableCallable__lambda_bf57de08030461cabecb2835eacd9fa0__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__AuthenticationStatus_____CopyableCallable__lambda_bf57de08030461cabecb2835eacd9fa0__
                        .size(),
                false,
                false,
                0x6124E59D01EE0EFC,
                0x6124E59D01EE0EFC },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__"
              "AuthenticationStatus_____CopyableCallable__lambda_ca68e6a4c2b7b73c91fea0ba7d9b5bc6__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__AuthenticationStatus_____CopyableCallable__lambda_ca68e6a4c2b7b73c91fea0ba7d9b5bc6__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__AuthenticationStatus_____CopyableCallable__lambda_ca68e6a4c2b7b73c91fea0ba7d9b5bc6__
                        .size(),
                false,
                false,
                0xB3D58EB3AE0A4808,
                0xB3D58EB3AE0A4808 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__"
              "AuthenticationStatus_____CopyableCallable__lambda_e0bfa2c8927732c4e281d2649add3849__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__AuthenticationStatus_____CopyableCallable__lambda_e0bfa2c8927732c4e281d2649add3849__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__AuthResult__bnet__Account__AuthenticationStatus_____CopyableCallable__lambda_e0bfa2c8927732c4e281d2649add3849__
                        .size(),
                false,
                false,
                0xBE345E4FAD823746,
                0xBE345E4FAD823746 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__ExternalAccountInfoResult__bnet__"
              "HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__"
              "ExternalAccountInfoResult__bnet__HttpResponseInfo_____ICopyableCallable__lambda_c2dd550c3b1908dd6607d96f060fdc04__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__ExternalAccountInfoResult__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__ExternalAccountInfoResult__bnet__HttpResponseInfo_____ICopyableCallable__lambda_c2dd550c3b1908dd6607d96f060fdc04__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__ExternalAccountInfoResult__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__ExternalAccountInfoResult__bnet__HttpResponseInfo_____ICopyableCallable__lambda_c2dd550c3b1908dd6607d96f060fdc04__
                        .size(),
                false,
                false,
                0xC24291EB49B4BD4D,
                0xC24291EB49B4BD4D },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__ExternalAccountInfoResult__bnet__"
              "HttpResponseInfo_____CopyableCallable__lambda_c2dd550c3b1908dd6607d96f060fdc04__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__ExternalAccountInfoResult__bnet__HttpResponseInfo_____CopyableCallable__lambda_c2dd550c3b1908dd6607d96f060fdc04__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__ExternalAccountInfoResult__bnet__HttpResponseInfo_____CopyableCallable__lambda_c2dd550c3b1908dd6607d96f060fdc04__
                        .size(),
                false,
                false,
                0xF03EEB4EED43C7EA,
                0xF03EEB4EED43C7EA },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__LinkingResult__bnet__HttpResponseInfo____"
              "_CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__LinkingResult__bnet__"
              "HttpResponseInfo_____ICopyableCallable__lambda_ebc9de367fd9436c006efd750a462274__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__LinkingResult__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__LinkingResult__bnet__HttpResponseInfo_____ICopyableCallable__lambda_ebc9de367fd9436c006efd750a462274__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__LinkingResult__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__LinkingResult__bnet__HttpResponseInfo_____ICopyableCallable__lambda_ebc9de367fd9436c006efd750a462274__
                        .size(),
                false,
                false,
                0x1E1DD2A12A21BC17,
                0x1E1DD2A12A21BC17 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__LinkingResult__bnet__HttpResponseInfo____"
              "_CopyableCallable__lambda_ebc9de367fd9436c006efd750a462274__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__LinkingResult__bnet__HttpResponseInfo_____CopyableCallable__lambda_ebc9de367fd9436c006efd750a462274__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Account__LinkingResult__bnet__HttpResponseInfo_____CopyableCallable__lambda_ebc9de367fd9436c006efd750a462274__
                        .size(),
                false,
                false,
                0xEA3943AB89F74126,
                0xEA3943AB89F74126 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__MOTD__Messages__bnet__HttpResponseInfo_____"
              "CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__MOTD__Messages__bnet__"
              "HttpResponseInfo_____ICopyableCallable__lambda_e01867cef1205c00e8c7edadaf518255__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__MOTD__Messages__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__MOTD__Messages__bnet__HttpResponseInfo_____ICopyableCallable__lambda_e01867cef1205c00e8c7edadaf518255__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__MOTD__Messages__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__MOTD__Messages__bnet__HttpResponseInfo_____ICopyableCallable__lambda_e01867cef1205c00e8c7edadaf518255__
                        .size(),
                false,
                false,
                0xBBDE786E5E1BB4D1,
                0xBBDE786E5E1BB4D1 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__MOTD__Messages__bnet__HttpResponseInfo_____"
              "CopyableCallable__lambda_e01867cef1205c00e8c7edadaf518255__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__MOTD__Messages__bnet__HttpResponseInfo_____CopyableCallable__lambda_e01867cef1205c00e8c7edadaf518255__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__MOTD__Messages__bnet__HttpResponseInfo_____CopyableCallable__lambda_e01867cef1205c00e8c7edadaf518255__
                        .size(),
                false,
                false,
                0x607A9B3148D701EE,
                0x607A9B3148D701EE },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Bundle__bnet__HttpResponseInfo_____"
              "CopyableCallable__lambda_d8d7aa5ad5983741e244fe5362712ecd__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Bundle__bnet__HttpResponseInfo_____CopyableCallable__lambda_d8d7aa5ad5983741e244fe5362712ecd__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Bundle__bnet__HttpResponseInfo_____CopyableCallable__lambda_d8d7aa5ad5983741e244fe5362712ecd__
                        .size(),
                false,
                false,
                0x94A735A0DFDD8299,
                0x94A735A0DFDD8299 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Collection__bnet__HttpResponseInfo_____"
              "CopyableCallable__lambda_49fbb219d9af7b4f36dd014c32901436__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Collection__bnet__HttpResponseInfo_____CopyableCallable__lambda_49fbb219d9af7b4f36dd014c32901436__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Collection__bnet__HttpResponseInfo_____CopyableCallable__lambda_49fbb219d9af7b4f36dd014c32901436__
                        .size(),
                false,
                false,
                0x1DF237DCACA7D01E,
                0x1DF237DCACA7D01E },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Collection__bnet__HttpResponseInfo_____"
              "CopyableCallable__lambda_5e73326145ba244a2320511712107396__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Collection__bnet__HttpResponseInfo_____CopyableCallable__lambda_5e73326145ba244a2320511712107396__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Collection__bnet__HttpResponseInfo_____CopyableCallable__lambda_5e73326145ba244a2320511712107396__
                        .size(),
                false,
                false,
                0xD64FAA73A67F0178,
                0xD64FAA73A67F0178 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Collection__bnet__HttpResponseInfo_____"
              "CopyableCallable__lambda_9a315ca27cd8bf429b1feb16fd219afa__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Collection__bnet__HttpResponseInfo_____CopyableCallable__lambda_9a315ca27cd8bf429b1feb16fd219afa__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Collection__bnet__HttpResponseInfo_____CopyableCallable__lambda_9a315ca27cd8bf429b1feb16fd219afa__
                        .size(),
                false,
                false,
                0x312FE811D0AF50A2,
                0x312FE811D0AF50A2 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Content__bnet__HttpResponseInfo_____"
              "CopyableCallable__lambda_19844420caa9a8145aec57e4c89aa2b4__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Content__bnet__HttpResponseInfo_____CopyableCallable__lambda_19844420caa9a8145aec57e4c89aa2b4__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Content__bnet__HttpResponseInfo_____CopyableCallable__lambda_19844420caa9a8145aec57e4c89aa2b4__
                        .size(),
                false,
                false,
                0x9CEDA8C63D3B2889,
                0x9CEDA8C63D3B2889 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Content__bnet__HttpResponseInfo_____"
              "CopyableCallable__lambda_280ded9727a1e26e5a87f1228a879209__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Content__bnet__HttpResponseInfo_____CopyableCallable__lambda_280ded9727a1e26e5a87f1228a879209__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Content__bnet__HttpResponseInfo_____CopyableCallable__lambda_280ded9727a1e26e5a87f1228a879209__
                        .size(),
                false,
                false,
                0x5AE3FF02BAFD33C6,
                0x5AE3FF02BAFD33C6 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Content__bnet__HttpResponseInfo_____"
              "CopyableCallable__lambda_3cb0228eaac2ad1f4e92a8e48c5a3976__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Content__bnet__HttpResponseInfo_____CopyableCallable__lambda_3cb0228eaac2ad1f4e92a8e48c5a3976__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Content__bnet__HttpResponseInfo_____CopyableCallable__lambda_3cb0228eaac2ad1f4e92a8e48c5a3976__
                        .size(),
                false,
                false,
                0x4E4741134DCB81BA,
                0x4E4741134DCB81BA },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Content__bnet__HttpResponseInfo_____"
              "CopyableCallable__lambda_ba75da216330e677d7d9aaf12f4e48d7__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Content__bnet__HttpResponseInfo_____CopyableCallable__lambda_ba75da216330e677d7d9aaf12f4e48d7__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Content__bnet__HttpResponseInfo_____CopyableCallable__lambda_ba75da216330e677d7d9aaf12f4e48d7__
                        .size(),
                false,
                false,
                0x7B19E2EE525E31A1,
                0x7B19E2EE525E31A1 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Content__bnet__HttpResponseInfo_____"
              "CopyableCallable__lambda_e2ea9900c811b1fc6dfbeda8b3a0dd5f__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Content__bnet__HttpResponseInfo_____CopyableCallable__lambda_e2ea9900c811b1fc6dfbeda8b3a0dd5f__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__Content__bnet__HttpResponseInfo_____CopyableCallable__lambda_e2ea9900c811b1fc6dfbeda8b3a0dd5f__
                        .size(),
                false,
                false,
                0x4244A94449A5FA33,
                0x4244A94449A5FA33 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__GetCuratedListResponse__bnet__"
              "HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__"
              "GetCuratedListResponse__bnet__HttpResponseInfo_____ICopyableCallable__lambda_f441b7a089aaaea6276058c22baa6c41__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__GetCuratedListResponse__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__GetCuratedListResponse__bnet__HttpResponseInfo_____ICopyableCallable__lambda_f441b7a089aaaea6276058c22baa6c41__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__GetCuratedListResponse__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__GetCuratedListResponse__bnet__HttpResponseInfo_____ICopyableCallable__lambda_f441b7a089aaaea6276058c22baa6c41__
                        .size(),
                false,
                false,
                0x5A758E2435EE8D93,
                0x5A758E2435EE8D93 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__GetCuratedListResponse__bnet__"
              "HttpResponseInfo_____CopyableCallable__lambda_7b2ae8c3b996c550abe404ad0e5b1e47__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__GetCuratedListResponse__bnet__HttpResponseInfo_____CopyableCallable__lambda_7b2ae8c3b996c550abe404ad0e5b1e47__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__GetCuratedListResponse__bnet__HttpResponseInfo_____CopyableCallable__lambda_7b2ae8c3b996c550abe404ad0e5b1e47__
                        .size(),
                false,
                false,
                0xEFC501D9F7E57CAE,
                0xEFC501D9F7E57CAE },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__GetCuratedListResponse__bnet__"
              "HttpResponseInfo_____CopyableCallable__lambda_f441b7a089aaaea6276058c22baa6c41__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__GetCuratedListResponse__bnet__HttpResponseInfo_____CopyableCallable__lambda_f441b7a089aaaea6276058c22baa6c41__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__GetCuratedListResponse__bnet__HttpResponseInfo_____CopyableCallable__lambda_f441b7a089aaaea6276058c22baa6c41__
                        .size(),
                false,
                false,
                0xABAEA7519AC94C5A,
                0xABAEA7519AC94C5A },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListBundlesResponse__bnet__HttpResponseInfo_"
              "____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListBundlesResponse__bnet__"
              "HttpResponseInfo_____ICopyableCallable__lambda_0a19a9583547489a643c1d25b09011dc__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListBundlesResponse__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListBundlesResponse__bnet__HttpResponseInfo_____ICopyableCallable__lambda_0a19a9583547489a643c1d25b09011dc__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListBundlesResponse__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListBundlesResponse__bnet__HttpResponseInfo_____ICopyableCallable__lambda_0a19a9583547489a643c1d25b09011dc__
                        .size(),
                false,
                false,
                0x48D1D5D1EB74A2A6,
                0x48D1D5D1EB74A2A6 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListBundlesResponse__bnet__HttpResponseInfo_"
              "____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListBundlesResponse__bnet__"
              "HttpResponseInfo_____ICopyableCallable__lambda_5416373e6c39c85026918ac685600025__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListBundlesResponse__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListBundlesResponse__bnet__HttpResponseInfo_____ICopyableCallable__lambda_5416373e6c39c85026918ac685600025__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListBundlesResponse__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListBundlesResponse__bnet__HttpResponseInfo_____ICopyableCallable__lambda_5416373e6c39c85026918ac685600025__
                        .size(),
                false,
                false,
                0x886E6FCF97DD8ED2,
                0x886E6FCF97DD8ED2 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListBundlesResponse__bnet__HttpResponseInfo_"
              "____CopyableCallable__lambda_0a19a9583547489a643c1d25b09011dc__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListBundlesResponse__bnet__HttpResponseInfo_____CopyableCallable__lambda_0a19a9583547489a643c1d25b09011dc__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListBundlesResponse__bnet__HttpResponseInfo_____CopyableCallable__lambda_0a19a9583547489a643c1d25b09011dc__
                        .size(),
                false,
                false,
                0x58CEC3129CD9081A,
                0x58CEC3129CD9081A },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListBundlesResponse__bnet__HttpResponseInfo_"
              "____CopyableCallable__lambda_5416373e6c39c85026918ac685600025__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListBundlesResponse__bnet__HttpResponseInfo_____CopyableCallable__lambda_5416373e6c39c85026918ac685600025__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListBundlesResponse__bnet__HttpResponseInfo_____CopyableCallable__lambda_5416373e6c39c85026918ac685600025__
                        .size(),
                false,
                false,
                0xB8754EEE371487B6,
                0xB8754EEE371487B6 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListBundlesResponse__bnet__HttpResponseInfo_"
              "____CopyableCallable__lambda_eb78b71c8d6cc9908f9dee665c73db75__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListBundlesResponse__bnet__HttpResponseInfo_____CopyableCallable__lambda_eb78b71c8d6cc9908f9dee665c73db75__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListBundlesResponse__bnet__HttpResponseInfo_____CopyableCallable__lambda_eb78b71c8d6cc9908f9dee665c73db75__
                        .size(),
                false,
                false,
                0xF72A8D6820BAD20D,
                0xF72A8D6820BAD20D },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListBundlesResponse__bnet__HttpResponseInfo_"
              "____CopyableCallable__lambda_f5038a3a46b07fd433adb1813db79985__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListBundlesResponse__bnet__HttpResponseInfo_____CopyableCallable__lambda_f5038a3a46b07fd433adb1813db79985__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListBundlesResponse__bnet__HttpResponseInfo_____CopyableCallable__lambda_f5038a3a46b07fd433adb1813db79985__
                        .size(),
                false,
                false,
                0xE9708880C742120F,
                0xE9708880C742120F },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListCategoriesResponse__bnet__"
              "HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__"
              "ListCategoriesResponse__bnet__HttpResponseInfo_____ICopyableCallable__lambda_bfe8378b8aa588e20458806ccc5cafad__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListCategoriesResponse__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListCategoriesResponse__bnet__HttpResponseInfo_____ICopyableCallable__lambda_bfe8378b8aa588e20458806ccc5cafad__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListCategoriesResponse__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListCategoriesResponse__bnet__HttpResponseInfo_____ICopyableCallable__lambda_bfe8378b8aa588e20458806ccc5cafad__
                        .size(),
                false,
                false,
                0x796196566EF920AA,
                0x796196566EF920AA },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListCategoriesResponse__bnet__"
              "HttpResponseInfo_____CopyableCallable__lambda_bfe8378b8aa588e20458806ccc5cafad__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListCategoriesResponse__bnet__HttpResponseInfo_____CopyableCallable__lambda_bfe8378b8aa588e20458806ccc5cafad__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListCategoriesResponse__bnet__HttpResponseInfo_____CopyableCallable__lambda_bfe8378b8aa588e20458806ccc5cafad__
                        .size(),
                false,
                false,
                0x6C27CA40CEC88259,
                0x6C27CA40CEC88259 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListCollectionResponse__bnet__"
              "HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__"
              "ListCollectionResponse__bnet__HttpResponseInfo_____ICopyableCallable__lambda_d4b5c51e81d59193dd702c093fbeb980__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListCollectionResponse__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListCollectionResponse__bnet__HttpResponseInfo_____ICopyableCallable__lambda_d4b5c51e81d59193dd702c093fbeb980__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListCollectionResponse__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListCollectionResponse__bnet__HttpResponseInfo_____ICopyableCallable__lambda_d4b5c51e81d59193dd702c093fbeb980__
                        .size(),
                false,
                false,
                0x564BBFD9544B54C0,
                0x564BBFD9544B54C0 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListCollectionResponse__bnet__"
              "HttpResponseInfo_____CopyableCallable__lambda_d4b5c51e81d59193dd702c093fbeb980__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListCollectionResponse__bnet__HttpResponseInfo_____CopyableCallable__lambda_d4b5c51e81d59193dd702c093fbeb980__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListCollectionResponse__bnet__HttpResponseInfo_____CopyableCallable__lambda_d4b5c51e81d59193dd702c093fbeb980__
                        .size(),
                false,
                false,
                0xEB23B5E773339DAB,
                0xEB23B5E773339DAB },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_"
              "____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__"
              "HttpResponseInfo_____ICopyableCallable__lambda_11e3dfc8128f97146ead8310cb7ea3c4__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____ICopyableCallable__lambda_11e3dfc8128f97146ead8310cb7ea3c4__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____ICopyableCallable__lambda_11e3dfc8128f97146ead8310cb7ea3c4__
                        .size(),
                false,
                false,
                0xD764DD7865E5D5A2,
                0xD764DD7865E5D5A2 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_"
              "____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__"
              "HttpResponseInfo_____ICopyableCallable__lambda_33e087ccc33c9566228bc51523154c11__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____ICopyableCallable__lambda_33e087ccc33c9566228bc51523154c11__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____ICopyableCallable__lambda_33e087ccc33c9566228bc51523154c11__
                        .size(),
                false,
                false,
                0xB5219CBF6736B051,
                0xB5219CBF6736B051 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_"
              "____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__"
              "HttpResponseInfo_____ICopyableCallable__lambda_3fbfdc5799edac0af451d6bbf3745028__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____ICopyableCallable__lambda_3fbfdc5799edac0af451d6bbf3745028__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____ICopyableCallable__lambda_3fbfdc5799edac0af451d6bbf3745028__
                        .size(),
                false,
                false,
                0x8C23FEBCCE0B6A6E,
                0x8C23FEBCCE0B6A6E },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_"
              "____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__"
              "HttpResponseInfo_____ICopyableCallable__lambda_488a31f8b3baba8d09d1b23060ebb378__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____ICopyableCallable__lambda_488a31f8b3baba8d09d1b23060ebb378__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____ICopyableCallable__lambda_488a31f8b3baba8d09d1b23060ebb378__
                        .size(),
                false,
                false,
                0xA871DEFEFAAA7489,
                0xA871DEFEFAAA7489 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_"
              "____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__"
              "HttpResponseInfo_____ICopyableCallable__lambda_5db3173522e76fa2612e891053a0c249__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____ICopyableCallable__lambda_5db3173522e76fa2612e891053a0c249__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____ICopyableCallable__lambda_5db3173522e76fa2612e891053a0c249__
                        .size(),
                false,
                false,
                0x118FFAC3BC9DDB59,
                0x118FFAC3BC9DDB59 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_"
              "____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__"
              "HttpResponseInfo_____ICopyableCallable__lambda_64ddf96ef1d7d7cb8bbc5b3760eb3041__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____ICopyableCallable__lambda_64ddf96ef1d7d7cb8bbc5b3760eb3041__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____ICopyableCallable__lambda_64ddf96ef1d7d7cb8bbc5b3760eb3041__
                        .size(),
                false,
                false,
                0xF6E2A9CEA7CC1ECC,
                0xF6E2A9CEA7CC1ECC },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_"
              "____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__"
              "HttpResponseInfo_____ICopyableCallable__lambda_72ad632ec4450f84072973c713edcddd__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____ICopyableCallable__lambda_72ad632ec4450f84072973c713edcddd__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____ICopyableCallable__lambda_72ad632ec4450f84072973c713edcddd__
                        .size(),
                false,
                false,
                0x55C07B4C276A077B,
                0x55C07B4C276A077B },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_"
              "____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__"
              "HttpResponseInfo_____ICopyableCallable__lambda_821275105d9be6e9f348459d3e27846b__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____ICopyableCallable__lambda_821275105d9be6e9f348459d3e27846b__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____ICopyableCallable__lambda_821275105d9be6e9f348459d3e27846b__
                        .size(),
                false,
                false,
                0xFC1EF3776049A70E,
                0xFC1EF3776049A70E },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_"
              "____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__"
              "HttpResponseInfo_____ICopyableCallable__lambda_a5795ecf1a4a81cb6d8e78fa65590e65__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____ICopyableCallable__lambda_a5795ecf1a4a81cb6d8e78fa65590e65__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____ICopyableCallable__lambda_a5795ecf1a4a81cb6d8e78fa65590e65__
                        .size(),
                false,
                false,
                0x79E70E449AFFEBA5,
                0x79E70E449AFFEBA5 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_"
              "____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__"
              "HttpResponseInfo_____ICopyableCallable__lambda_b2ba0ed3210bccf27d0153a98ed4a72d__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____ICopyableCallable__lambda_b2ba0ed3210bccf27d0153a98ed4a72d__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____ICopyableCallable__lambda_b2ba0ed3210bccf27d0153a98ed4a72d__
                        .size(),
                false,
                false,
                0x1359FB5D6ABC905E,
                0x1359FB5D6ABC905E },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_"
              "____CopyableCallable__lambda_0334f3ea506f392b6646d961847017d0__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CopyableCallable__lambda_0334f3ea506f392b6646d961847017d0__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CopyableCallable__lambda_0334f3ea506f392b6646d961847017d0__
                        .size(),
                false,
                false,
                0xD580816C94708F76,
                0xD580816C94708F76 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_"
              "____CopyableCallable__lambda_11e3dfc8128f97146ead8310cb7ea3c4__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CopyableCallable__lambda_11e3dfc8128f97146ead8310cb7ea3c4__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CopyableCallable__lambda_11e3dfc8128f97146ead8310cb7ea3c4__
                        .size(),
                false,
                false,
                0xF3CF0421C1001F96,
                0xF3CF0421C1001F96 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_"
              "____CopyableCallable__lambda_33e087ccc33c9566228bc51523154c11__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CopyableCallable__lambda_33e087ccc33c9566228bc51523154c11__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CopyableCallable__lambda_33e087ccc33c9566228bc51523154c11__
                        .size(),
                false,
                false,
                0xAE162B282EDD157D,
                0xAE162B282EDD157D },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_"
              "____CopyableCallable__lambda_3fbfdc5799edac0af451d6bbf3745028__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CopyableCallable__lambda_3fbfdc5799edac0af451d6bbf3745028__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CopyableCallable__lambda_3fbfdc5799edac0af451d6bbf3745028__
                        .size(),
                false,
                false,
                0x9B64FAC2720E2852,
                0x9B64FAC2720E2852 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_"
              "____CopyableCallable__lambda_488a31f8b3baba8d09d1b23060ebb378__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CopyableCallable__lambda_488a31f8b3baba8d09d1b23060ebb378__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CopyableCallable__lambda_488a31f8b3baba8d09d1b23060ebb378__
                        .size(),
                false,
                false,
                0xB17EB4EEA8379E05,
                0xB17EB4EEA8379E05 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_"
              "____CopyableCallable__lambda_5db3173522e76fa2612e891053a0c249__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CopyableCallable__lambda_5db3173522e76fa2612e891053a0c249__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CopyableCallable__lambda_5db3173522e76fa2612e891053a0c249__
                        .size(),
                false,
                false,
                0xA768D10E278F1DFD,
                0xA768D10E278F1DFD },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_"
              "____CopyableCallable__lambda_64ddf96ef1d7d7cb8bbc5b3760eb3041__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CopyableCallable__lambda_64ddf96ef1d7d7cb8bbc5b3760eb3041__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CopyableCallable__lambda_64ddf96ef1d7d7cb8bbc5b3760eb3041__
                        .size(),
                false,
                false,
                0x72907EAE64F04A08,
                0x72907EAE64F04A08 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_"
              "____CopyableCallable__lambda_72ad632ec4450f84072973c713edcddd__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CopyableCallable__lambda_72ad632ec4450f84072973c713edcddd__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CopyableCallable__lambda_72ad632ec4450f84072973c713edcddd__
                        .size(),
                false,
                false,
                0x6FA5123373B65357,
                0x6FA5123373B65357 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_"
              "____CopyableCallable__lambda_821275105d9be6e9f348459d3e27846b__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CopyableCallable__lambda_821275105d9be6e9f348459d3e27846b__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CopyableCallable__lambda_821275105d9be6e9f348459d3e27846b__
                        .size(),
                false,
                false,
                0x98B600DAD7649F22,
                0x98B600DAD7649F22 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_"
              "____CopyableCallable__lambda_83c0c6d7897936d7f5f63d2879161653__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CopyableCallable__lambda_83c0c6d7897936d7f5f63d2879161653__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CopyableCallable__lambda_83c0c6d7897936d7f5f63d2879161653__
                        .size(),
                false,
                false,
                0xDB57038209579566,
                0xDB57038209579566 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_"
              "____CopyableCallable__lambda_a5795ecf1a4a81cb6d8e78fa65590e65__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CopyableCallable__lambda_a5795ecf1a4a81cb6d8e78fa65590e65__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CopyableCallable__lambda_a5795ecf1a4a81cb6d8e78fa65590e65__
                        .size(),
                false,
                false,
                0xBCFEB2E503A56021,
                0xBCFEB2E503A56021 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_"
              "____CopyableCallable__lambda_b2ba0ed3210bccf27d0153a98ed4a72d__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CopyableCallable__lambda_b2ba0ed3210bccf27d0153a98ed4a72d__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CopyableCallable__lambda_b2ba0ed3210bccf27d0153a98ed4a72d__
                        .size(),
                false,
                false,
                0x2C3AD3EC5F61DCDA,
                0x2C3AD3EC5F61DCDA },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_"
              "____CopyableCallable__lambda_b2bc74e0f239af68c8bfd8eb6d188245__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CopyableCallable__lambda_b2bc74e0f239af68c8bfd8eb6d188245__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ListContentResponse__bnet__HttpResponseInfo_____CopyableCallable__lambda_b2bc74e0f239af68c8bfd8eb6d188245__
                        .size(),
                false,
                false,
                0x6A11727B79FF192F,
                0x6A11727B79FF192F },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__MultipartUploadSession__bnet__"
              "HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__"
              "MultipartUploadSession__bnet__HttpResponseInfo_____ICopyableCallable__lambda_7a31e167553e9afbc526f28bcd4a3dd6__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__MultipartUploadSession__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__MultipartUploadSession__bnet__HttpResponseInfo_____ICopyableCallable__lambda_7a31e167553e9afbc526f28bcd4a3dd6__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__MultipartUploadSession__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__MultipartUploadSession__bnet__HttpResponseInfo_____ICopyableCallable__lambda_7a31e167553e9afbc526f28bcd4a3dd6__
                        .size(),
                false,
                false,
                0xFCE8138A2D780755,
                0xFCE8138A2D780755 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__MultipartUploadSession__bnet__"
              "HttpResponseInfo_____CopyableCallable__lambda_7a31e167553e9afbc526f28bcd4a3dd6__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__MultipartUploadSession__bnet__HttpResponseInfo_____CopyableCallable__lambda_7a31e167553e9afbc526f28bcd4a3dd6__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__MultipartUploadSession__bnet__HttpResponseInfo_____CopyableCallable__lambda_7a31e167553e9afbc526f28bcd4a3dd6__
                        .size(),
                false,
                false,
                0xD410DEC5FE64038E,
                0xD410DEC5FE64038E },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ReleaseNote__bnet__HttpResponseInfo_____"
              "CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ReleaseNote__bnet__"
              "HttpResponseInfo_____ICopyableCallable__lambda_87f3477ec2164b75511a3457e032a12e__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ReleaseNote__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ReleaseNote__bnet__HttpResponseInfo_____ICopyableCallable__lambda_87f3477ec2164b75511a3457e032a12e__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ReleaseNote__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ReleaseNote__bnet__HttpResponseInfo_____ICopyableCallable__lambda_87f3477ec2164b75511a3457e032a12e__
                        .size(),
                false,
                false,
                0xF5AA3B25484C9204,
                0xF5AA3B25484C9204 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ReleaseNote__bnet__HttpResponseInfo_____"
              "CopyableCallable__lambda_011b78ece2e776a201ecd4d2f293fd79__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ReleaseNote__bnet__HttpResponseInfo_____CopyableCallable__lambda_011b78ece2e776a201ecd4d2f293fd79__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ReleaseNote__bnet__HttpResponseInfo_____CopyableCallable__lambda_011b78ece2e776a201ecd4d2f293fd79__
                        .size(),
                false,
                false,
                0xB34E1C8D4F273B31,
                0xB34E1C8D4F273B31 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ReleaseNote__bnet__HttpResponseInfo_____"
              "CopyableCallable__lambda_87f3477ec2164b75511a3457e032a12e__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ReleaseNote__bnet__HttpResponseInfo_____CopyableCallable__lambda_87f3477ec2164b75511a3457e032a12e__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__ReleaseNote__bnet__HttpResponseInfo_____CopyableCallable__lambda_87f3477ec2164b75511a3457e032a12e__
                        .size(),
                false,
                false,
                0xB572FB9223BFBAA3,
                0xB572FB9223BFBAA3 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__SearchCuratedListsResponse__bnet__"
              "HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__"
              "SearchCuratedListsResponse__bnet__HttpResponseInfo_____ICopyableCallable__lambda_5fd8b127f17e4690dbc033cf519d6408__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__SearchCuratedListsResponse__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__SearchCuratedListsResponse__bnet__HttpResponseInfo_____ICopyableCallable__lambda_5fd8b127f17e4690dbc033cf519d6408__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__SearchCuratedListsResponse__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__SearchCuratedListsResponse__bnet__HttpResponseInfo_____ICopyableCallable__lambda_5fd8b127f17e4690dbc033cf519d6408__
                        .size(),
                false,
                false,
                0xF1E637177C4C39A1,
                0xF1E637177C4C39A1 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__SearchCuratedListsResponse__bnet__"
              "HttpResponseInfo_____CopyableCallable__lambda_5fd8b127f17e4690dbc033cf519d6408__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__SearchCuratedListsResponse__bnet__HttpResponseInfo_____CopyableCallable__lambda_5fd8b127f17e4690dbc033cf519d6408__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Mods__SearchCuratedListsResponse__bnet__HttpResponseInfo_____CopyableCallable__lambda_5fd8b127f17e4690dbc033cf519d6408__
                        .size(),
                false,
                false,
                0xDAE1951B82979F7F,
                0xDAE1951B82979F7F },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__TitleStorage__DownloadData__bnet__"
              "HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__TitleStorage__"
              "DownloadData__bnet__HttpResponseInfo_____ICopyableCallable__lambda_4a833c8bf71aaedb68aece769b989460__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__TitleStorage__DownloadData__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__TitleStorage__DownloadData__bnet__HttpResponseInfo_____ICopyableCallable__lambda_4a833c8bf71aaedb68aece769b989460__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__TitleStorage__DownloadData__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__TitleStorage__DownloadData__bnet__HttpResponseInfo_____ICopyableCallable__lambda_4a833c8bf71aaedb68aece769b989460__
                        .size(),
                false,
                false,
                0xB1538BFFD33FDA4E,
                0xB1538BFFD33FDA4E },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__TitleStorage__DownloadData__bnet__"
              "HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__TitleStorage__"
              "DownloadData__bnet__HttpResponseInfo_____ICopyableCallable__lambda_79fcc4ddb51e666be605deeafa59c90a__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__TitleStorage__DownloadData__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__TitleStorage__DownloadData__bnet__HttpResponseInfo_____ICopyableCallable__lambda_79fcc4ddb51e666be605deeafa59c90a__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__TitleStorage__DownloadData__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__TitleStorage__DownloadData__bnet__HttpResponseInfo_____ICopyableCallable__lambda_79fcc4ddb51e666be605deeafa59c90a__
                        .size(),
                false,
                false,
                0xDFDD6C81D73BF223,
                0xDFDD6C81D73BF223 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__TitleStorage__DownloadData__bnet__"
              "HttpResponseInfo_____CopyableCallable__lambda_4a833c8bf71aaedb68aece769b989460__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__TitleStorage__DownloadData__bnet__HttpResponseInfo_____CopyableCallable__lambda_4a833c8bf71aaedb68aece769b989460__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__TitleStorage__DownloadData__bnet__HttpResponseInfo_____CopyableCallable__lambda_4a833c8bf71aaedb68aece769b989460__
                        .size(),
                false,
                false,
                0xD526203794A6F6AA,
                0xD526203794A6F6AA },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__TitleStorage__DownloadData__bnet__"
              "HttpResponseInfo_____CopyableCallable__lambda_79fcc4ddb51e666be605deeafa59c90a__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__TitleStorage__DownloadData__bnet__HttpResponseInfo_____CopyableCallable__lambda_79fcc4ddb51e666be605deeafa59c90a__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__TitleStorage__DownloadData__bnet__HttpResponseInfo_____CopyableCallable__lambda_79fcc4ddb51e666be605deeafa59c90a__
                        .size(),
                false,
                false,
                0x737F05D4DE6EB3AF,
                0x737F05D4DE6EB3AF },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Wallet__Balance__bnet__HttpResponseInfo_____"
              "CopyableCallable__lambda_bf29759697eaf8d5eeed6d87f32bf029__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Wallet__Balance__bnet__HttpResponseInfo_____CopyableCallable__lambda_bf29759697eaf8d5eeed6d87f32bf029__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Wallet__Balance__bnet__HttpResponseInfo_____CopyableCallable__lambda_bf29759697eaf8d5eeed6d87f32bf029__
                        .size(),
                false,
                false,
                0x7BFC2050B8ED6790,
                0x2434371D508B4396 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Wallet__PurchasePreviewResult__bnet__"
              "HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Wallet__"
              "PurchasePreviewResult__bnet__HttpResponseInfo_____ICopyableCallable__lambda_807c29676888dab46b652176270b2966__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Wallet__PurchasePreviewResult__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Wallet__PurchasePreviewResult__bnet__HttpResponseInfo_____ICopyableCallable__lambda_807c29676888dab46b652176270b2966__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Wallet__PurchasePreviewResult__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Wallet__PurchasePreviewResult__bnet__HttpResponseInfo_____ICopyableCallable__lambda_807c29676888dab46b652176270b2966__
                        .size(),
                false,
                false,
                0x7817AC4BB32DF1B7,
                0x7817AC4BB32DF1B7 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Wallet__PurchasePreviewResult__bnet__"
              "HttpResponseInfo_____CopyableCallable__lambda_807c29676888dab46b652176270b2966__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Wallet__PurchasePreviewResult__bnet__HttpResponseInfo_____CopyableCallable__lambda_807c29676888dab46b652176270b2966__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Wallet__PurchasePreviewResult__bnet__HttpResponseInfo_____CopyableCallable__lambda_807c29676888dab46b652176270b2966__
                        .size(),
                false,
                false,
                0xDEB9AC66C2645E81,
                0xDEB9AC66C2645E81 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Wallet__PurchaseResult__bnet__HttpResponseInfo____"
              "_CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Wallet__PurchaseResult__bnet__"
              "HttpResponseInfo_____ICopyableCallable__lambda_d024ee770db9e2b7c007557f0aca2ef8__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Wallet__PurchaseResult__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Wallet__PurchaseResult__bnet__HttpResponseInfo_____ICopyableCallable__lambda_d024ee770db9e2b7c007557f0aca2ef8__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Wallet__PurchaseResult__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Wallet__PurchaseResult__bnet__HttpResponseInfo_____ICopyableCallable__lambda_d024ee770db9e2b7c007557f0aca2ef8__
                        .size(),
                false,
                false,
                0x3229B399200065FB,
                0x3229B399200065FB },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Wallet__PurchaseResult__bnet__HttpResponseInfo____"
              "_CopyableCallable__lambda_d024ee770db9e2b7c007557f0aca2ef8__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Wallet__PurchaseResult__bnet__HttpResponseInfo_____CopyableCallable__lambda_d024ee770db9e2b7c007557f0aca2ef8__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Wallet__PurchaseResult__bnet__HttpResponseInfo_____CopyableCallable__lambda_d024ee770db9e2b7c007557f0aca2ef8__
                        .size(),
                false,
                false,
                0xF37C04D713C02923,
                0xF37C04D713C02923 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Wallet__PurchaseResult__bnet__HttpResponseInfo____"
              "_CopyableCallable__lambda_fce559dc0e0d343f4b4e66666cd3217e__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Wallet__PurchaseResult__bnet__HttpResponseInfo_____CopyableCallable__lambda_fce559dc0e0d343f4b4e66666cd3217e__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__Wallet__PurchaseResult__bnet__HttpResponseInfo_____CopyableCallable__lambda_fce559dc0e0d343f4b4e66666cd3217e__
                        .size(),
                false,
                false,
                0x997088CBB1C55CC8,
                0xF2DA17EB2A36F4DE },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__impl__FixedVector_bnet__Legal__DocumentResult_5_1_"
              "1_bnet__impl__StdAllocator_bnet__Legal__DocumentResult____bnet__Legal__AcceptDocumentsStatus_____CopyableCallable__lambda_e3c247c7320b6e556d66d3657c12b32a__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__impl__FixedVector_bnet__Legal__DocumentResult_5_1_1_bnet__impl__StdAllocator_bnet__Legal__DocumentResult____bnet__Legal__AcceptDocumentsStatus_____CopyableCallable__lambda_e3c247c7320b6e556d66d3657c12b32a__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__impl__FixedVector_bnet__Legal__DocumentResult_5_1_1_bnet__impl__StdAllocator_bnet__Legal__DocumentResult____bnet__Legal__AcceptDocumentsStatus_____CopyableCallable__lambda_e3c247c7320b6e556d66d3657c12b32a__
                        .size(),
                false,
                false,
                0x18EBB21C45690ADB,
                0x18EBB21C45690ADB },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__impl__FixedVector_bnet__Legal__Document_5_1_1_"
              "bnet__impl__StdAllocator_bnet__Legal__Document____bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_"
              "bnet__CallbackParams_bnet__UniquePtr_bnet__impl__FixedVector_bnet__Legal__Document_5_1_1_bnet__impl__StdAllocator_bnet__Legal__Document____bnet__HttpResponseInfo___"
              "__ICopyableCallable__lambda_207ceef7ce8d7d2573a247f40580b845__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__impl__FixedVector_bnet__Legal__Document_5_1_1_bnet__impl__StdAllocator_bnet__Legal__Document____bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__impl__FixedVector_bnet__Legal__Document_5_1_1_bnet__impl__StdAllocator_bnet__Legal__Document____bnet__HttpResponseInfo_____ICopyableCallable__lambda_207ceef7ce8d7d2573a247f40580b845__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__impl__FixedVector_bnet__Legal__Document_5_1_1_bnet__impl__StdAllocator_bnet__Legal__Document____bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__impl__FixedVector_bnet__Legal__Document_5_1_1_bnet__impl__StdAllocator_bnet__Legal__Document____bnet__HttpResponseInfo_____ICopyableCallable__lambda_207ceef7ce8d7d2573a247f40580b845__
                        .size(),
                false,
                false,
                0xFD162BD59208A8BF,
                0xFD162BD59208A8BF },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__impl__FixedVector_bnet__Legal__Document_5_1_1_"
              "bnet__impl__StdAllocator_bnet__Legal__Document____bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_"
              "bnet__CallbackParams_bnet__UniquePtr_bnet__impl__FixedVector_bnet__Legal__Document_5_1_1_bnet__impl__StdAllocator_bnet__Legal__Document____bnet__HttpResponseInfo___"
              "__ICopyableCallable__lambda_ea79fcca329a4abbf6ff605b0628b773__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__impl__FixedVector_bnet__Legal__Document_5_1_1_bnet__impl__StdAllocator_bnet__Legal__Document____bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__impl__FixedVector_bnet__Legal__Document_5_1_1_bnet__impl__StdAllocator_bnet__Legal__Document____bnet__HttpResponseInfo_____ICopyableCallable__lambda_ea79fcca329a4abbf6ff605b0628b773__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__impl__FixedVector_bnet__Legal__Document_5_1_1_bnet__impl__StdAllocator_bnet__Legal__Document____bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__impl__FixedVector_bnet__Legal__Document_5_1_1_bnet__impl__StdAllocator_bnet__Legal__Document____bnet__HttpResponseInfo_____ICopyableCallable__lambda_ea79fcca329a4abbf6ff605b0628b773__
                        .size(),
                false,
                false,
                0xBA7956B9C736BD4D,
                0xBA7956B9C736BD4D },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__impl__FixedVector_bnet__Legal__Document_5_1_1_"
              "bnet__impl__StdAllocator_bnet__Legal__Document____bnet__HttpResponseInfo_____CopyableCallable__lambda_207ceef7ce8d7d2573a247f40580b845__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__impl__FixedVector_bnet__Legal__Document_5_1_1_bnet__impl__StdAllocator_bnet__Legal__Document____bnet__HttpResponseInfo_____CopyableCallable__lambda_207ceef7ce8d7d2573a247f40580b845__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__impl__FixedVector_bnet__Legal__Document_5_1_1_bnet__impl__StdAllocator_bnet__Legal__Document____bnet__HttpResponseInfo_____CopyableCallable__lambda_207ceef7ce8d7d2573a247f40580b845__
                        .size(),
                false,
                false,
                0x2D95BB1E8FA56359,
                0x2D95BB1E8FA56359 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__impl__FixedVector_bnet__Legal__Document_5_1_1_"
              "bnet__impl__StdAllocator_bnet__Legal__Document____bnet__HttpResponseInfo_____CopyableCallable__lambda_ea79fcca329a4abbf6ff605b0628b773__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__impl__FixedVector_bnet__Legal__Document_5_1_1_bnet__impl__StdAllocator_bnet__Legal__Document____bnet__HttpResponseInfo_____CopyableCallable__lambda_ea79fcca329a4abbf6ff605b0628b773__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_bnet__impl__FixedVector_bnet__Legal__Document_5_1_1_bnet__impl__StdAllocator_bnet__Legal__Document____bnet__HttpResponseInfo_____CopyableCallable__lambda_ea79fcca329a4abbf6ff605b0628b773__
                        .size(),
                false,
                false,
                0x47675DAA5C500153,
                0x47675DAA5C500153 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_std__vector_bnet__Entitlements__Item_bnet__impl__"
              "StdAllocator_bnet__Entitlements__Item____bnet__HttpResponseInfo_____CopyableCallable__lambda_34c2de899831ef32a3ce3adf126c34d5__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_std__vector_bnet__Entitlements__Item_bnet__impl__StdAllocator_bnet__Entitlements__Item____bnet__HttpResponseInfo_____CopyableCallable__lambda_34c2de899831ef32a3ce3adf126c34d5__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__UniquePtr_std__vector_bnet__Entitlements__Item_bnet__impl__StdAllocator_bnet__Entitlements__Item____bnet__HttpResponseInfo_____CopyableCallable__lambda_34c2de899831ef32a3ce3adf126c34d5__
                        .size(),
                false,
                false,
                0x10ACE9D3E7735727,
                0x10ACE9D3E7735727 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__impl__FixedString_2048_1_1_bnet__impl__StdAllocator_char___bnet__"
              "HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__impl__FixedString_2048_1_1_bnet_"
              "_impl__StdAllocator_char___bnet__HttpResponseInfo_____ICopyableCallable__lambda_850352f01067750e1a63258a75e3e52a__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__impl__FixedString_2048_1_1_bnet__impl__StdAllocator_char___bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__impl__FixedString_2048_1_1_bnet__impl__StdAllocator_char___bnet__HttpResponseInfo_____ICopyableCallable__lambda_850352f01067750e1a63258a75e3e52a__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__impl__FixedString_2048_1_1_bnet__impl__StdAllocator_char___bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__impl__FixedString_2048_1_1_bnet__impl__StdAllocator_char___bnet__HttpResponseInfo_____ICopyableCallable__lambda_850352f01067750e1a63258a75e3e52a__
                        .size(),
                false,
                false,
                0x752DB1D7DD364827,
                0x752DB1D7DD364827 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__impl__FixedString_2048_1_1_bnet__impl__StdAllocator_char___bnet__"
              "HttpResponseInfo_____CopyableCallable__lambda_850352f01067750e1a63258a75e3e52a__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__impl__FixedString_2048_1_1_bnet__impl__StdAllocator_char___bnet__HttpResponseInfo_____CopyableCallable__lambda_850352f01067750e1a63258a75e3e52a__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet__impl__FixedString_2048_1_1_bnet__impl__StdAllocator_char___bnet__HttpResponseInfo_____CopyableCallable__lambda_850352f01067750e1a63258a75e3e52a__
                        .size(),
                false,
                false,
                0xB464D4168CB296B3,
                0xB464D4168CB296B3 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CallableBase_bnet_std__"
              "detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____ICopyableCallable__lambda_"
              "084b388a05d378e142dad9a3c2e195ed__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____ICopyableCallable__lambda_084b388a05d378e142dad9a3c2e195ed__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____ICopyableCallable__lambda_084b388a05d378e142dad9a3c2e195ed__
                        .size(),
                false,
                false,
                0x2CF8A97376D468F4,
                0x2CF8A97376D468F4 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CallableBase_bnet_std__"
              "detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____ICopyableCallable__lambda_"
              "996cdf0862a56af86372b0f56da3e7fc__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____ICopyableCallable__lambda_996cdf0862a56af86372b0f56da3e7fc__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____ICopyableCallable__lambda_996cdf0862a56af86372b0f56da3e7fc__
                        .size(),
                false,
                false,
                0xE498733ED745A773,
                0xE498733ED745A773 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CallableBase_bnet_std__"
              "detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____ICopyableCallable__lambda_"
              "9cc4381cb528551df1adb7b5fc690a8e__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____ICopyableCallable__lambda_9cc4381cb528551df1adb7b5fc690a8e__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____ICopyableCallable__lambda_9cc4381cb528551df1adb7b5fc690a8e__
                        .size(),
                false,
                false,
                0xEBF2B47BE77D6615,
                0xEBF2B47BE77D6615 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CallableBase_bnet_std__"
              "detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____ICopyableCallable__lambda_"
              "c52bf3fa64981bb2fac1cf8941423930__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____ICopyableCallable__lambda_c52bf3fa64981bb2fac1cf8941423930__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____ICopyableCallable__lambda_c52bf3fa64981bb2fac1cf8941423930__
                        .size(),
                false,
                false,
                0xC2A6C608869DF100,
                0xC2A6C608869DF100 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_"
              "04364feec46ca23c904cf67120bbb977__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_04364feec46ca23c904cf67120bbb977__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_04364feec46ca23c904cf67120bbb977__
                        .size(),
                false,
                false,
                0x9B8C32812837B219,
                0x9B8C32812837B219 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_"
              "084b388a05d378e142dad9a3c2e195ed__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_084b388a05d378e142dad9a3c2e195ed__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_084b388a05d378e142dad9a3c2e195ed__
                        .size(),
                false,
                false,
                0x4DB1B30826132C5F,
                0x4DB1B30826132C5F },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_"
              "11d18c60610d650d2f78796d0d278e87__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_11d18c60610d650d2f78796d0d278e87__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_11d18c60610d650d2f78796d0d278e87__
                        .size(),
                false,
                false,
                0x924572B607945ECC,
                0x924572B607945ECC },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_"
              "133c1da527c611c9dcda295aefdf806d__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_133c1da527c611c9dcda295aefdf806d__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_133c1da527c611c9dcda295aefdf806d__
                        .size(),
                false,
                false,
                0xD7C1937BD0F184AB,
                0xD7C1937BD0F184AB },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_"
              "1656df761702a34a262b091507cce5f7__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_1656df761702a34a262b091507cce5f7__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_1656df761702a34a262b091507cce5f7__
                        .size(),
                false,
                false,
                0x601C6088056044F9,
                0x601C6088056044F9 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_"
              "3be0cd93eee1a525d5980446f7145a43__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_3be0cd93eee1a525d5980446f7145a43__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_3be0cd93eee1a525d5980446f7145a43__
                        .size(),
                false,
                false,
                0x2C6AEA46B5ACF579,
                0x2C6AEA46B5ACF579 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_"
              "41fd7ee57d994a684c6bd214f348446e__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_41fd7ee57d994a684c6bd214f348446e__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_41fd7ee57d994a684c6bd214f348446e__
                        .size(),
                false,
                false,
                0x68B6226D15C7BA4B,
                0x68B6226D15C7BA4B },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_"
              "4d412f9360f2e770764471adcb40583d__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_4d412f9360f2e770764471adcb40583d__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_4d412f9360f2e770764471adcb40583d__
                        .size(),
                false,
                false,
                0xAD255EEFA7D55715,
                0xAD255EEFA7D55715 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_"
              "60f66320e7ff53969a066e9bb5390d87__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_60f66320e7ff53969a066e9bb5390d87__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_60f66320e7ff53969a066e9bb5390d87__
                        .size(),
                false,
                false,
                0x25965B691982FBB0,
                0x25965B691982FBB0 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_"
              "6923c7db47795dd1ace1b80563a447ad__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_6923c7db47795dd1ace1b80563a447ad__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_6923c7db47795dd1ace1b80563a447ad__
                        .size(),
                false,
                false,
                0x81694D9D81D9123E,
                0x81694D9D81D9123E },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_"
              "7c6a748cf7ef983a0d58de9288ce9768__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_7c6a748cf7ef983a0d58de9288ce9768__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_7c6a748cf7ef983a0d58de9288ce9768__
                        .size(),
                false,
                false,
                0xC8CDF97A0C65B1F7,
                0x707FEA3DBDA506EA },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_"
              "81362fefa0bafdc97634a2e2e71c0582__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_81362fefa0bafdc97634a2e2e71c0582__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_81362fefa0bafdc97634a2e2e71c0582__
                        .size(),
                false,
                false,
                0x707FEA3DBDA506EA,
                0x707FEA3DBDA506EA },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_"
              "84ba32da379f1a5a62094d61327152df__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_84ba32da379f1a5a62094d61327152df__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_84ba32da379f1a5a62094d61327152df__
                        .size(),
                false,
                false,
                0x58EF21C37D84D92A,
                0x58EF21C37D84D92A },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_"
              "996cdf0862a56af86372b0f56da3e7fc__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_996cdf0862a56af86372b0f56da3e7fc__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_996cdf0862a56af86372b0f56da3e7fc__
                        .size(),
                false,
                false,
                0x9063FC29619C8394,
                0x9063FC29619C8394 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_"
              "9cc4381cb528551df1adb7b5fc690a8e__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_9cc4381cb528551df1adb7b5fc690a8e__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_9cc4381cb528551df1adb7b5fc690a8e__
                        .size(),
                false,
                false,
                0x9263813B8FE16D9E,
                0x9263813B8FE16D9E },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_"
              "adea97f238d027e01a467b281ee4d039__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_adea97f238d027e01a467b281ee4d039__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_adea97f238d027e01a467b281ee4d039__
                        .size(),
                false,
                false,
                0x9AFE76650956BF04,
                0x9AFE76650956BF04 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_"
              "af1c5628e4452240cdaa04843329f091__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_af1c5628e4452240cdaa04843329f091__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_af1c5628e4452240cdaa04843329f091__
                        .size(),
                false,
                false,
                0x5059643DF319E3E8,
                0x5059643DF319E3E8 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_"
              "c52bf3fa64981bb2fac1cf8941423930__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_c52bf3fa64981bb2fac1cf8941423930__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_c52bf3fa64981bb2fac1cf8941423930__
                        .size(),
                false,
                false,
                0xC9F579D636DC0E63,
                0xC9F579D636DC0E63 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_"
              "d4e662662591968f723ad2e6b67bd457__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_d4e662662591968f723ad2e6b67bd457__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_d4e662662591968f723ad2e6b67bd457__
                        .size(),
                false,
                false,
                0xD06ED1E835A1D61A,
                0xD06ED1E835A1D61A },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_"
              "ec7833b5bfb3ef55e5ada91b58a80c43__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_ec7833b5bfb3ef55e5ada91b58a80c43__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bnet_std__void_t_bnet__HttpResponseInfo_____CopyableCallable__lambda_ec7833b5bfb3ef55e5ada91b58a80c43__
                        .size(),
                false,
                false,
                0x17A735AE2BF920B2,
                0x17A735AE2BF920B2 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bool_bnet__HttpResponseInfo_____CopyableCallable__lambda_"
              "463900ed92a2f8fa13b2115620e21f94__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bool_bnet__HttpResponseInfo_____CopyableCallable__lambda_463900ed92a2f8fa13b2115620e21f94__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bool_bnet__HttpResponseInfo_____CopyableCallable__lambda_463900ed92a2f8fa13b2115620e21f94__
                        .size(),
                false,
                false,
                0x35B29CB2AB6AFFE8,
                0x35B29CB2AB6AFFE8 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bool_bnet__HttpResponseInfo_____CopyableCallable__lambda_"
              "b74693073e62dfe3900e7755047d3b0e__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bool_bnet__HttpResponseInfo_____CopyableCallable__lambda_b74693073e62dfe3900e7755047d3b0e__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_bool_bnet__HttpResponseInfo_____CopyableCallable__lambda_b74693073e62dfe3900e7755047d3b0e__
                        .size(),
                false,
                false,
                0xAA076FEFD1B8B5CD,
                0xAA076FEFD1B8B5CD },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__ChunkUploadedResult__bnet__HttpResponseInfo_____"
              "CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__ChunkUploadedResult__bnet__"
              "HttpResponseInfo_____ICopyableCallable__lambda_d7df5299aa0dfb1534894b6ffcff0625__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__ChunkUploadedResult__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__ChunkUploadedResult__bnet__HttpResponseInfo_____ICopyableCallable__lambda_d7df5299aa0dfb1534894b6ffcff0625__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__ChunkUploadedResult__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__ChunkUploadedResult__bnet__HttpResponseInfo_____ICopyableCallable__lambda_d7df5299aa0dfb1534894b6ffcff0625__
                        .size(),
                false,
                false,
                0x6C562E082663F477,
                0x6C562E082663F477 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__ChunkUploadedResult__bnet__HttpResponseInfo_____"
              "CopyableCallable__lambda_d7df5299aa0dfb1534894b6ffcff0625__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__ChunkUploadedResult__bnet__HttpResponseInfo_____CopyableCallable__lambda_d7df5299aa0dfb1534894b6ffcff0625__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__ChunkUploadedResult__bnet__HttpResponseInfo_____CopyableCallable__lambda_d7df5299aa0dfb1534894b6ffcff0625__
                        .size(),
                false,
                false,
                0x3DD3296250A58614,
                0x3DD3296250A58614 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____"
              "CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo____"
              "_ICopyableCallable__lambda_1e115a34fa92652d7d9402011643d019__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____ICopyableCallable__lambda_1e115a34fa92652d7d9402011643d019__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____ICopyableCallable__lambda_1e115a34fa92652d7d9402011643d019__
                        .size(),
                false,
                false,
                0xCCDE5F682D85F0B2,
                0xCCDE5F682D85F0B2 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____"
              "CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo____"
              "_ICopyableCallable__lambda_2b76ba565249035e0e0b9371d08c8fe7__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____ICopyableCallable__lambda_2b76ba565249035e0e0b9371d08c8fe7__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____ICopyableCallable__lambda_2b76ba565249035e0e0b9371d08c8fe7__
                        .size(),
                false,
                false,
                0x2C3F602FEAF66323,
                0x2C3F602FEAF66323 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____"
              "CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo____"
              "_ICopyableCallable__lambda_7c37f3bf68b03652d4d832adc8cadd47__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____ICopyableCallable__lambda_7c37f3bf68b03652d4d832adc8cadd47__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____ICopyableCallable__lambda_7c37f3bf68b03652d4d832adc8cadd47__
                        .size(),
                false,
                false,
                0xDF9C1FEBDD9C22B6,
                0xDF9C1FEBDD9C22B6 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____"
              "CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo____"
              "_ICopyableCallable__lambda_f6cd55725bab799c0df422d8ec2e2b8b__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____ICopyableCallable__lambda_f6cd55725bab799c0df422d8ec2e2b8b__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____ICopyableCallable__lambda_f6cd55725bab799c0df422d8ec2e2b8b__
                        .size(),
                false,
                false,
                0xC8539F1A4A3245A8,
                0xC8539F1A4A3245A8 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____"
              "CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo____"
              "_ICopyableCallable__lambda_fdb04e1446b41b3a03dc00eeab0c0a2e__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____ICopyableCallable__lambda_fdb04e1446b41b3a03dc00eeab0c0a2e__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____ICopyableCallable__lambda_fdb04e1446b41b3a03dc00eeab0c0a2e__
                        .size(),
                false,
                false,
                0xB7527C877192FEEA,
                0xBDF5931D8144A794 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____"
              "CopyableCallable__lambda_1e115a34fa92652d7d9402011643d019__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____CopyableCallable__lambda_1e115a34fa92652d7d9402011643d019__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____CopyableCallable__lambda_1e115a34fa92652d7d9402011643d019__
                        .size(),
                false,
                false,
                0x87085D2C264C1894,
                0x87085D2C264C1894 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____"
              "CopyableCallable__lambda_2b76ba565249035e0e0b9371d08c8fe7__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____CopyableCallable__lambda_2b76ba565249035e0e0b9371d08c8fe7__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____CopyableCallable__lambda_2b76ba565249035e0e0b9371d08c8fe7__
                        .size(),
                false,
                false,
                0x707C62BE2B762311,
                0x707C62BE2B762311 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____"
              "CopyableCallable__lambda_7c37f3bf68b03652d4d832adc8cadd47__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____CopyableCallable__lambda_7c37f3bf68b03652d4d832adc8cadd47__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____CopyableCallable__lambda_7c37f3bf68b03652d4d832adc8cadd47__
                        .size(),
                false,
                false,
                0x5DE4BBAD2CA8C4C4,
                0x5DE4BBAD2CA8C4C4 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____"
              "CopyableCallable__lambda_f6cd55725bab799c0df422d8ec2e2b8b__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____CopyableCallable__lambda_f6cd55725bab799c0df422d8ec2e2b8b__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____CopyableCallable__lambda_f6cd55725bab799c0df422d8ec2e2b8b__
                        .size(),
                false,
                false,
                0xBBDF9E2D4A548DCA,
                0xBBDF9E2D4A548DCA },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____"
              "CopyableCallable__lambda_fdb04e1446b41b3a03dc00eeab0c0a2e__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____CopyableCallable__lambda_fdb04e1446b41b3a03dc00eeab0c0a2e__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__CallbackParams_std__shared_ptr_bnet__FileChunk__bnet__HttpResponseInfo_____CopyableCallable__lambda_fdb04e1446b41b3a03dc00eeab0c0a2e__
                        .size(),
                false,
                false,
                0xF134B5A055F0B6A4,
                0x2ABE37C65E76CA2A },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__ErrorParamsconst____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__"
              "attrib__Copyable_void_bnet__ErrorParamsconst____ICopyableCallable__lambda_bbfd5e8558b619ffb79bd8e12735f62e__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__ErrorParamsconst____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__ErrorParamsconst____ICopyableCallable__lambda_bbfd5e8558b619ffb79bd8e12735f62e__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__ErrorParamsconst____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__ErrorParamsconst____ICopyableCallable__lambda_bbfd5e8558b619ffb79bd8e12735f62e__
                        .size(),
                false,
                false,
                0xB108EB41E1E28CED,
                0xDB79D7020C401894 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__ErrorParamsconst____CopyableCallable__lambda_bbfd5e8558b619ffb79bd8e12735f62e__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__ErrorParamsconst____CopyableCallable__lambda_bbfd5e8558b619ffb79bd8e12735f62e__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__ErrorParamsconst____CopyableCallable__lambda_bbfd5e8558b619ffb79bd8e12735f62e__
                        .size(),
                false,
                false,
                0x1394C594E6FD120A,
                0xA1C4BF3D388945BB },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__LogParamsconst____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib_"
              "_Copyable_void_bnet__LogParamsconst____ICopyableCallable_void___bnet__LogParamsconst__",
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__LogParamsconst____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__LogParamsconst____ICopyableCallable_void___bnet__LogParamsconst__
                        .data(),
                RE::VTABLE::
                    bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__LogParamsconst____CallableBase_bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__LogParamsconst____ICopyableCallable_void___bnet__LogParamsconst__
                        .size(),
                false,
                false,
                0xC945AAD852F2CB1A,
                0xC945AAD852F2CB1A },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__LogParamsconst____CopyableCallable_void___bnet__LogParamsconst__",
                RE::VTABLE::bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__LogParamsconst____CopyableCallable_void___bnet__LogParamsconst__.data(),
                RE::VTABLE::bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_bnet__LogParamsconst____CopyableCallable_void___bnet__LogParamsconst__.size(),
                false,
                false,
                0x9196D00896465781,
                0x9196D00896465781 },
            { "bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_void____CopyableCallable__lambda_13d2e06e1fac2400d44b33ed03b580d5__",
                RE::VTABLE::bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_void____CopyableCallable__lambda_13d2e06e1fac2400d44b33ed03b580d5__.data(),
                RE::VTABLE::bnet_std__detail__FunctionImpl_bnet_std__detail__attrib__Copyable_void_void____CopyableCallable__lambda_13d2e06e1fac2400d44b33ed03b580d5__.size(),
                false,
                false,
                0x5692F63700E2A3FF,
                0x5692F63700E2A3FF },
            { "bps__client__BIEventClient__BulkEventsResult",
                RE::VTABLE::bps__client__BIEventClient__BulkEventsResult.data(),
                RE::VTABLE::bps__client__BIEventClient__BulkEventsResult.size(),
                false,
                false,
                0xCA8E705D6494611C,
                0xCA8E705D6494611C },
            { "bps__client__BIEventClient__CreateSessionResult",
                RE::VTABLE::bps__client__BIEventClient__CreateSessionResult.data(),
                RE::VTABLE::bps__client__BIEventClient__CreateSessionResult.size(),
                false,
                false,
                0xBEC4544F540D39A3,
                0xBEC4544F540D39A3 },
            { "bps__client__BaseRequestImpl",
                RE::VTABLE::bps__client__BaseRequestImpl.data(),
                RE::VTABLE::bps__client__BaseRequestImpl.size(),
                false,
                false,
                0xF82E05050A846305,
                0xF82E05050A846305 },
            { "bps__client__RequestImpl_bps__client__BIEventClient__BulkEventsResult_std__function_void_bps__client__BIEventClient__BulkEventsResult___bps__client__"
              "BIGatewayErrorCode_bps__client__DefaultEvaluator_",
                RE::VTABLE::
                    bps__client__RequestImpl_bps__client__BIEventClient__BulkEventsResult_std__function_void_bps__client__BIEventClient__BulkEventsResult___bps__client__BIGatewayErrorCode_bps__client__DefaultEvaluator_
                        .data(),
                RE::VTABLE::
                    bps__client__RequestImpl_bps__client__BIEventClient__BulkEventsResult_std__function_void_bps__client__BIEventClient__BulkEventsResult___bps__client__BIGatewayErrorCode_bps__client__DefaultEvaluator_
                        .size(),
                false,
                false,
                0xD6C14E937149AF08,
                0xD6C14E937149AF08 },
            { "bps__client__RequestImpl_bps__client__BIEventClient__CreateSessionResult_std__function_void_bps__client__BIEventClient__CreateSessionResult___bps__client__"
              "BIGatewayErrorCode_bps__client__DefaultEvaluator_",
                RE::VTABLE::
                    bps__client__RequestImpl_bps__client__BIEventClient__CreateSessionResult_std__function_void_bps__client__BIEventClient__CreateSessionResult___bps__client__BIGatewayErrorCode_bps__client__DefaultEvaluator_
                        .data(),
                RE::VTABLE::
                    bps__client__RequestImpl_bps__client__BIEventClient__CreateSessionResult_std__function_void_bps__client__BIEventClient__CreateSessionResult___bps__client__BIGatewayErrorCode_bps__client__DefaultEvaluator_
                        .size(),
                false,
                false,
                0x7B6FCE826D22F56A,
                0x7B6FCE826D22F56A },
            { "bps__client__RequestShortCircuitImpl_bps__client__BIEventClient__BulkEventsResult_std__function_void_bps__client__BIEventClient__BulkEventsResult___bps__client__"
              "BIGatewayErrorCode_bps__client__DefaultEvaluator_",
                RE::VTABLE::
                    bps__client__RequestShortCircuitImpl_bps__client__BIEventClient__BulkEventsResult_std__function_void_bps__client__BIEventClient__BulkEventsResult___bps__client__BIGatewayErrorCode_bps__client__DefaultEvaluator_
                        .data(),
                RE::VTABLE::
                    bps__client__RequestShortCircuitImpl_bps__client__BIEventClient__BulkEventsResult_std__function_void_bps__client__BIEventClient__BulkEventsResult___bps__client__BIGatewayErrorCode_bps__client__DefaultEvaluator_
                        .size(),
                false,
                false,
                0xDCB2014816908B35,
                0xDCB2014816908B35 },
            { "bps__client__Services", RE::VTABLE::bps__client__Services.data(), RE::VTABLE::bps__client__Services.size(), false, false, 0x93C29FA21D73E65B, 0x93C29FA21D73E65B },
            { "bps__client__WebResult_bps__client__BIGatewayErrorCode_0_bps__client__BIEventClient__kResultNameBulkSend_",
                RE::VTABLE::bps__client__WebResult_bps__client__BIGatewayErrorCode_0_bps__client__BIEventClient__kResultNameBulkSend_.data(),
                RE::VTABLE::bps__client__WebResult_bps__client__BIGatewayErrorCode_0_bps__client__BIEventClient__kResultNameBulkSend_.size(),
                false,
                false,
                0xF813F1CB544451D2,
                0xF813F1CB544451D2 },
            { "bps__client__WebResult_bps__client__BIGatewayErrorCode_0_bps__client__BIEventClient__kResultNameCreate_",
                RE::VTABLE::bps__client__WebResult_bps__client__BIGatewayErrorCode_0_bps__client__BIEventClient__kResultNameCreate_.data(),
                RE::VTABLE::bps__client__WebResult_bps__client__BIGatewayErrorCode_0_bps__client__BIEventClient__kResultNameCreate_.size(),
                false,
                false,
                0x2CFBE9A598945898,
                0x2CFBE9A598945898 },
            { "bps__shared__PlatformResult_bps__client__BIGatewayErrorCode_0_bps__client__BIEventClient__kResultNameBulkSend_",
                RE::VTABLE::bps__shared__PlatformResult_bps__client__BIGatewayErrorCode_0_bps__client__BIEventClient__kResultNameBulkSend_.data(),
                RE::VTABLE::bps__shared__PlatformResult_bps__client__BIGatewayErrorCode_0_bps__client__BIEventClient__kResultNameBulkSend_.size(),
                false,
                false,
                0x9B8AE3073E63D7F9,
                0x9B8AE3073E63D7F9 },
            { "bps__shared__PlatformResult_bps__client__BIGatewayErrorCode_0_bps__client__BIEventClient__kResultNameCreate_",
                RE::VTABLE::bps__shared__PlatformResult_bps__client__BIGatewayErrorCode_0_bps__client__BIEventClient__kResultNameCreate_.data(),
                RE::VTABLE::bps__shared__PlatformResult_bps__client__BIGatewayErrorCode_0_bps__client__BIEventClient__kResultNameCreate_.size(),
                false,
                false,
                0x0269022525C4DB3B,
                0x0269022525C4DB3B },
            { "downloadConfirmResetCallback",
                RE::VTABLE::downloadConfirmResetCallback.data(),
                RE::VTABLE::downloadConfirmResetCallback.size(),
                false,
                false,
                0xF26A72A80685F344,
                0xF26A72A80685F344 },
            { "nlohmann__detail__exception",
                RE::VTABLE::nlohmann__detail__exception.data(),
                RE::VTABLE::nlohmann__detail__exception.size(),
                false,
                false,
                0x964F43B5D2F503C2,
                0x964F43B5D2F503C2 },
            { "nlohmann__detail__input_buffer_adapter",
                RE::VTABLE::nlohmann__detail__input_buffer_adapter.data(),
                RE::VTABLE::nlohmann__detail__input_buffer_adapter.size(),
                false,
                false,
                0x4CD4625A3ECD1F9E,
                0x4CD4625A3ECD1F9E },
            { "nlohmann__detail__out_of_range",
                RE::VTABLE::nlohmann__detail__out_of_range.data(),
                RE::VTABLE::nlohmann__detail__out_of_range.size(),
                false,
                false,
                0xBD8C736556D4CB2F,
                0xBD8C736556D4CB2F },
            { "nlohmann__detail__output_string_adapter_char_std__basic_string_char_std__char_traits_char__std__allocator_char___",
                RE::VTABLE::nlohmann__detail__output_string_adapter_char_std__basic_string_char_std__char_traits_char__std__allocator_char___.data(),
                RE::VTABLE::nlohmann__detail__output_string_adapter_char_std__basic_string_char_std__char_traits_char__std__allocator_char___.size(),
                false,
                false,
                0x452FBFA133A86D02,
                0x452FBFA133A86D02 },
            { "nlohmann__detail__parse_error",
                RE::VTABLE::nlohmann__detail__parse_error.data(),
                RE::VTABLE::nlohmann__detail__parse_error.size(),
                false,
                false,
                0x9FA9635A61556EFD,
                0x9FA9635A61556EFD },
            { "std___Func_impl_GameScript____StoryEventArguments_GameScript____FormStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                RE::VTABLE::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____FormStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__
                        .data(),
                RE::VTABLE::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____FormStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__
                        .size(),
                false,
                false,
                0x619A6A2583255762,
                0x619A6A2583255762 },
            { "std___Func_impl_GameScript____StoryEventArguments_GameScript____KeywordStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__UIntStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                RE::VTABLE::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____KeywordStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__
                        .data(),
                RE::VTABLE::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____KeywordStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__
                        .size(),
                false,
                false,
                0xFA1FF8006E1082EB,
                0xFA1FF8006E1082EB },
            { "std___Func_impl_GameScript____StoryEventArguments_GameScript____LocationStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                RE::VTABLE::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____LocationStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__
                        .data(),
                RE::VTABLE::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____LocationStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__
                        .size(),
                false,
                false,
                0x6E2722A4B298E6D7,
                0x6E2722A4B298E6D7 },
            { "std___Func_impl_GameScript____StoryEventArguments_GameScript____LocationStoryEventArgConverter_GameScript__A0x3f7f3736__FormStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                RE::VTABLE::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____LocationStoryEventArgConverter_GameScript__A0x3f7f3736__FormStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__
                        .data(),
                RE::VTABLE::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____LocationStoryEventArgConverter_GameScript__A0x3f7f3736__FormStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__
                        .size(),
                false,
                false,
                0x58462D8A81727251,
                0x58462D8A81727251 },
            { "std___Func_impl_GameScript____StoryEventArguments_GameScript____LocationStoryEventArgConverter_GameScript__A0x3f7f3736__FormStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                RE::VTABLE::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____LocationStoryEventArgConverter_GameScript__A0x3f7f3736__FormStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__
                        .data(),
                RE::VTABLE::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____LocationStoryEventArgConverter_GameScript__A0x3f7f3736__FormStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__
                        .size(),
                false,
                false,
                0xE95B90F5947AA510,
                0xE95B90F5947AA510 },
            { "std___Func_impl_GameScript____StoryEventArguments_GameScript____LocationStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                RE::VTABLE::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____LocationStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__
                        .data(),
                RE::VTABLE::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____LocationStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__
                        .size(),
                false,
                false,
                0x0242B3D0BADECD6E,
                0x0242B3D0BADECD6E },
            { "std___Func_impl_GameScript____StoryEventArguments_GameScript____LocationStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                RE::VTABLE::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____LocationStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__
                        .data(),
                RE::VTABLE::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____LocationStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__
                        .size(),
                false,
                false,
                0x65E36972207D9A19,
                0x65E36972207D9A19 },
            { "std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__BoolStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                RE::VTABLE::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__BoolStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__
                        .data(),
                RE::VTABLE::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__BoolStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__
                        .size(),
                false,
                false,
                0xEC38729601955D29,
                0xEC38729601955D29 },
            { "std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                RE::VTABLE::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__
                        .data(),
                RE::VTABLE::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__
                        .size(),
                false,
                false,
                0x8F4919C570EC5C11,
                0x8F4919C570EC5C11 },
            { "std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__FormStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                RE::VTABLE::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__FormStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__
                        .data(),
                RE::VTABLE::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__FormStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__
                        .size(),
                false,
                false,
                0xD28EA8A783DE49B3,
                0xD28EA8A783DE49B3 },
            { "std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__FormStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                RE::VTABLE::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__FormStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__
                        .data(),
                RE::VTABLE::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__FormStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__
                        .size(),
                false,
                false,
                0x592F6A818719F76A,
                0x592F6A818719F76A },
            { "std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                RE::VTABLE::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__
                        .data(),
                RE::VTABLE::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__
                        .size(),
                false,
                false,
                0xDE7D66E0BC9E0E10,
                0xDE7D66E0BC9E0E10 },
            { "std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__FormStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                RE::VTABLE::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__FormStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__
                        .data(),
                RE::VTABLE::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__FormStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__
                        .size(),
                false,
                false,
                0x92339064E9E67D6C,
                0x92339064E9E67D6C },
            { "std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                RE::VTABLE::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__
                        .data(),
                RE::VTABLE::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__
                        .size(),
                false,
                false,
                0x9E761B76439EFED3,
                0x9E761B76439EFED3 },
            { "std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                RE::VTABLE::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__
                        .data(),
                RE::VTABLE::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__
                        .size(),
                false,
                false,
                0xBB3150284D16766C,
                0xBB3150284D16766C },
            { "std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__FormStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                RE::VTABLE::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__FormStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__
                        .data(),
                RE::VTABLE::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__FormStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__
                        .size(),
                false,
                false,
                0xC09081DD01D96292,
                0xC09081DD01D96292 },
            { "std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__FormStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                RE::VTABLE::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__FormStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__
                        .data(),
                RE::VTABLE::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__FormStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__
                        .size(),
                false,
                false,
                0x506E25370CB0854B,
                0x506E25370CB0854B },
            { "std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__BoolStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                RE::VTABLE::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__BoolStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__
                        .data(),
                RE::VTABLE::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__BoolStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__
                        .size(),
                false,
                false,
                0xFC1BBD372F704923,
                0xFC1BBD372F704923 },
            { "std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                RE::VTABLE::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__
                        .data(),
                RE::VTABLE::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__
                        .size(),
                false,
                false,
                0xF955EBCE851424F4,
                0xF955EBCE851424F4 },
            { "std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__FormStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                RE::VTABLE::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__FormStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__
                        .data(),
                RE::VTABLE::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__FormStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__
                        .size(),
                false,
                false,
                0x40EA0B5874B529B5,
                0x40EA0B5874B529B5 },
            { "std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__FormStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                RE::VTABLE::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__FormStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__
                        .data(),
                RE::VTABLE::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__FormStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__
                        .size(),
                false,
                false,
                0x453E472D4A80143A,
                0x453E472D4A80143A },
            { "std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                RE::VTABLE::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__
                        .data(),
                RE::VTABLE::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__
                        .size(),
                false,
                false,
                0xCC5E715DBF854E93,
                0xCC5E715DBF854E93 },
            { "std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                RE::VTABLE::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__
                        .data(),
                RE::VTABLE::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__LocationStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__
                        .size(),
                false,
                false,
                0xDE66DB5925DB2F36,
                0xDE66DB5925DB2F36 },
            { "std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                RE::VTABLE::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__
                        .data(),
                RE::VTABLE::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__RefStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__
                        .size(),
                false,
                false,
                0xB3D27147C76E9C46,
                0xB3D27147C76E9C46 },
            { "std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                RE::VTABLE::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__
                        .data(),
                RE::VTABLE::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____RefStoryEventArgConverter_GameScript__A0x3f7f3736__UIntStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__
                        .size(),
                false,
                false,
                0x0D191ADD4AE97B85,
                0x0D191ADD4AE97B85 },
            { "std___Func_impl_GameScript____StoryEventArguments_GameScript____UIntStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__"
              "A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                RE::VTABLE::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____UIntStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__
                        .data(),
                RE::VTABLE::
                    std___Func_impl_GameScript____StoryEventArguments_GameScript____UIntStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter_GameScript__A0x3f7f3736__EmptyStoryEventArgConverter__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__
                        .size(),
                false,
                false,
                0x318C4F30B34795D0,
                0x318C4F30B34795D0 },
            { "std___Func_impl__lambda_06f857225a9ce0a5950eb677f7c96397__BSTThreadScrapSTLAllocator_void__void_ExtraDataList_",
                RE::VTABLE::std___Func_impl__lambda_06f857225a9ce0a5950eb677f7c96397__BSTThreadScrapSTLAllocator_void__void_ExtraDataList_.data(),
                RE::VTABLE::std___Func_impl__lambda_06f857225a9ce0a5950eb677f7c96397__BSTThreadScrapSTLAllocator_void__void_ExtraDataList_.size(),
                false,
                false,
                0x5310AF3AA1ABBD97,
                0xDB7A244F1C8C55BA },
            { "std___Func_impl__lambda_08422ee4392915c7c003e4c081005e41__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_unsignedint_float_",
                RE::VTABLE::std___Func_impl__lambda_08422ee4392915c7c003e4c081005e41__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_unsignedint_float_.data(),
                RE::VTABLE::std___Func_impl__lambda_08422ee4392915c7c003e4c081005e41__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_unsignedint_float_.size(),
                false,
                false,
                0x423D57A14CC76B8B,
                0xE3B1EA151E5CECED },
            { "std___Func_impl__lambda_0b696036bcf09b35e00412b9076af511__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                RE::VTABLE::std___Func_impl__lambda_0b696036bcf09b35e00412b9076af511__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__.data(),
                RE::VTABLE::std___Func_impl__lambda_0b696036bcf09b35e00412b9076af511__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__.size(),
                false,
                false,
                0xB9770E7F41E348D0,
                0xCBF2C02502064871 },
            { "std___Func_impl__lambda_11e2f218445018748c5c4bd3b8b32b50__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                RE::VTABLE::std___Func_impl__lambda_11e2f218445018748c5c4bd3b8b32b50__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__.data(),
                RE::VTABLE::std___Func_impl__lambda_11e2f218445018748c5c4bd3b8b32b50__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__.size(),
                false,
                false,
                0x3ABEAB97E6534449,
                0xDC2F8AF002EDFA01 },
            { "std___Func_impl__lambda_1cd32f9343b5f37c119927f1eac85d05__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                RE::VTABLE::std___Func_impl__lambda_1cd32f9343b5f37c119927f1eac85d05__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__.data(),
                RE::VTABLE::std___Func_impl__lambda_1cd32f9343b5f37c119927f1eac85d05__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__.size(),
                false,
                false,
                0x9D230FF680FD1281,
                0x968B5341D755735A },
            { "std___Func_impl__lambda_1eb68865f5ae85d9c18376aaed880fa6__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                RE::VTABLE::std___Func_impl__lambda_1eb68865f5ae85d9c18376aaed880fa6__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__.data(),
                RE::VTABLE::std___Func_impl__lambda_1eb68865f5ae85d9c18376aaed880fa6__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__.size(),
                false,
                false,
                0xC0BA862A1520B020,
                0x60B7B8346E40C898 },
            { "std___Func_impl__lambda_2d8aa9f06e0fc7869cc0369a57b2b5b3__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_unsignedint_float_",
                RE::VTABLE::std___Func_impl__lambda_2d8aa9f06e0fc7869cc0369a57b2b5b3__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_unsignedint_float_.data(),
                RE::VTABLE::std___Func_impl__lambda_2d8aa9f06e0fc7869cc0369a57b2b5b3__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_unsignedint_float_.size(),
                false,
                false,
                0x5DA7F1F2B497ED34,
                0x0DAE805D7C89B265 },
            { "std___Func_impl__lambda_4075fa8302de1e15b3d9edc4d45e176e__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                RE::VTABLE::std___Func_impl__lambda_4075fa8302de1e15b3d9edc4d45e176e__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__.data(),
                RE::VTABLE::std___Func_impl__lambda_4075fa8302de1e15b3d9edc4d45e176e__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__.size(),
                false,
                false,
                0x8597C4199D85BD36,
                0x705CADE937C521A9 },
            { "std___Func_impl__lambda_43358c48c03afe7a813de37c254a03ae__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_unsignedint_float_",
                RE::VTABLE::std___Func_impl__lambda_43358c48c03afe7a813de37c254a03ae__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_unsignedint_float_.data(),
                RE::VTABLE::std___Func_impl__lambda_43358c48c03afe7a813de37c254a03ae__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_unsignedint_float_.size(),
                false,
                false,
                0xA36548A2724CDFAB,
                0xFA32683F2CDD7E27 },
            { "std___Func_impl__lambda_47bbc02a55c6baf7560ded9db57f22b2__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_unsignedint_float_",
                RE::VTABLE::std___Func_impl__lambda_47bbc02a55c6baf7560ded9db57f22b2__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_unsignedint_float_.data(),
                RE::VTABLE::std___Func_impl__lambda_47bbc02a55c6baf7560ded9db57f22b2__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_unsignedint_float_.size(),
                false,
                false,
                0x49ADC983E1DD44DB,
                0x92EEBC88C2F2BAEC },
            { "std___Func_impl__lambda_4dd7a6596bce9cc88314cc1ff96854d4__BSTThreadScrapSTLAllocator_void__void_ExtraDataList_",
                RE::VTABLE::std___Func_impl__lambda_4dd7a6596bce9cc88314cc1ff96854d4__BSTThreadScrapSTLAllocator_void__void_ExtraDataList_.data(),
                RE::VTABLE::std___Func_impl__lambda_4dd7a6596bce9cc88314cc1ff96854d4__BSTThreadScrapSTLAllocator_void__void_ExtraDataList_.size(),
                false,
                false,
                0xAC25C7C04C74FAF1,
                0x42AFD198255F528B },
            { "std___Func_impl__lambda_5729da4102f30924e33327a97707da7d__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_unsignedint_float_",
                RE::VTABLE::std___Func_impl__lambda_5729da4102f30924e33327a97707da7d__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_unsignedint_float_.data(),
                RE::VTABLE::std___Func_impl__lambda_5729da4102f30924e33327a97707da7d__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_unsignedint_float_.size(),
                false,
                false,
                0xB155F3A5868402E7,
                0x6A295A5D7DC98C09 },
            { "std___Func_impl__lambda_71570db2fcdc81ff43c1736ad78c0cd7__BSTThreadScrapSTLAllocator_void__void_ExtraDataList_",
                RE::VTABLE::std___Func_impl__lambda_71570db2fcdc81ff43c1736ad78c0cd7__BSTThreadScrapSTLAllocator_void__void_ExtraDataList_.data(),
                RE::VTABLE::std___Func_impl__lambda_71570db2fcdc81ff43c1736ad78c0cd7__BSTThreadScrapSTLAllocator_void__void_ExtraDataList_.size(),
                false,
                false,
                0x6EB309FFC8C4A462,
                0xD7EB82EDF1ACB26B },
            { "std___Func_impl__lambda_76fd139a63c08fa7953b7c80c80bb207__BSTThreadScrapSTLAllocator_void__void_ExtraDataList_",
                RE::VTABLE::std___Func_impl__lambda_76fd139a63c08fa7953b7c80c80bb207__BSTThreadScrapSTLAllocator_void__void_ExtraDataList_.data(),
                RE::VTABLE::std___Func_impl__lambda_76fd139a63c08fa7953b7c80c80bb207__BSTThreadScrapSTLAllocator_void__void_ExtraDataList_.size(),
                false,
                false,
                0x1EDF1BA31E355B8F,
                0xC1B6419B3CDCD332 },
            { "std___Func_impl__lambda_7e797499a3aaa644f320fbaa5acc2e01__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_BSScript__Object_",
                RE::VTABLE::std___Func_impl__lambda_7e797499a3aaa644f320fbaa5acc2e01__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_BSScript__Object_.data(),
                RE::VTABLE::std___Func_impl__lambda_7e797499a3aaa644f320fbaa5acc2e01__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_BSScript__Object_.size(),
                false,
                false,
                0x1B6D1865CA3E9D58,
                0x87C87AF02F668EA8 },
            { "std___Func_impl__lambda_82864f39968bae662e113e8a955cf7ee__BSTThreadScrapSTLAllocator_void__void_ExtraDataList_",
                RE::VTABLE::std___Func_impl__lambda_82864f39968bae662e113e8a955cf7ee__BSTThreadScrapSTLAllocator_void__void_ExtraDataList_.data(),
                RE::VTABLE::std___Func_impl__lambda_82864f39968bae662e113e8a955cf7ee__BSTThreadScrapSTLAllocator_void__void_ExtraDataList_.size(),
                false,
                false,
                0x5061F1CF7CEDA737,
                0x78E8EF351AF6F546 },
            { "std___Func_impl__lambda_8e1f1817f98de2119c5daf8e537fbfc5__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_unsignedint_float_",
                RE::VTABLE::std___Func_impl__lambda_8e1f1817f98de2119c5daf8e537fbfc5__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_unsignedint_float_.data(),
                RE::VTABLE::std___Func_impl__lambda_8e1f1817f98de2119c5daf8e537fbfc5__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_unsignedint_float_.size(),
                false,
                false,
                0x0AEB28A4F8191913,
                0xA096B75E0B72417C },
            { "std___Func_impl__lambda_8ec73def180e9ad3385a243423aa86d9__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_BSScript__Object_",
                RE::VTABLE::std___Func_impl__lambda_8ec73def180e9ad3385a243423aa86d9__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_BSScript__Object_.data(),
                RE::VTABLE::std___Func_impl__lambda_8ec73def180e9ad3385a243423aa86d9__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_BSScript__Object_.size(),
                false,
                false,
                0x1A9DE4C2796E10A9,
                0x82BB8A8A2787C767 },
            { "std___Func_impl__lambda_9690aee82f45e0651d4e992548555a6c__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                RE::VTABLE::std___Func_impl__lambda_9690aee82f45e0651d4e992548555a6c__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__.data(),
                RE::VTABLE::std___Func_impl__lambda_9690aee82f45e0651d4e992548555a6c__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__.size(),
                false,
                false,
                0x7A7303F11D78904E,
                0xD23FAA4AA03030C4 },
            { "std___Func_impl__lambda_978129fbe358cfd9f398926944e44ee0__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_BSScript__Object_",
                RE::VTABLE::std___Func_impl__lambda_978129fbe358cfd9f398926944e44ee0__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_BSScript__Object_.data(),
                RE::VTABLE::std___Func_impl__lambda_978129fbe358cfd9f398926944e44ee0__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_BSScript__Object_.size(),
                false,
                false,
                0xEEADAA2D18354933,
                0x8D7247590FE8AE76 },
            { "std___Func_impl__lambda_b9adcb3fa9d46b9c5968c6e8e692b2a7__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_unsignedint_float_",
                RE::VTABLE::std___Func_impl__lambda_b9adcb3fa9d46b9c5968c6e8e692b2a7__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_unsignedint_float_.data(),
                RE::VTABLE::std___Func_impl__lambda_b9adcb3fa9d46b9c5968c6e8e692b2a7__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_unsignedint_float_.size(),
                false,
                false,
                0x8C964855BCF08A06,
                0xD69D82472C41EBE5 },
            { "std___Func_impl__lambda_ce84d1b1210185931541728085d0d1ea__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                RE::VTABLE::std___Func_impl__lambda_ce84d1b1210185931541728085d0d1ea__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__.data(),
                RE::VTABLE::std___Func_impl__lambda_ce84d1b1210185931541728085d0d1ea__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__.size(),
                false,
                false,
                0xBED35164BDA70CCD,
                0x8C0A13691FF855DB },
            { "std___Func_impl__lambda_d2074e2e2dcc63a4a937e73f1825d524__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_unsignedint_float_",
                RE::VTABLE::std___Func_impl__lambda_d2074e2e2dcc63a4a937e73f1825d524__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_unsignedint_float_.data(),
                RE::VTABLE::std___Func_impl__lambda_d2074e2e2dcc63a4a937e73f1825d524__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_unsignedint_float_.size(),
                false,
                false,
                0x70C17AF8D2D656E1,
                0x64683D5AF4AC609A },
            { "std___Func_impl__lambda_d82724c8e790e27a839a27bb49b5c3a0__BSTThreadScrapSTLAllocator_void__void_ExtraDataList_",
                RE::VTABLE::std___Func_impl__lambda_d82724c8e790e27a839a27bb49b5c3a0__BSTThreadScrapSTLAllocator_void__void_ExtraDataList_.data(),
                RE::VTABLE::std___Func_impl__lambda_d82724c8e790e27a839a27bb49b5c3a0__BSTThreadScrapSTLAllocator_void__void_ExtraDataList_.size(),
                false,
                false,
                0xCCBCAFBA5E8BD608,
                0x3147F576CF0224B4 },
            { "std___Func_impl__lambda_da11243bc8d0ec6088f45955fb3b82a8__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_unsignedint_float_",
                RE::VTABLE::std___Func_impl__lambda_da11243bc8d0ec6088f45955fb3b82a8__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_unsignedint_float_.data(),
                RE::VTABLE::std___Func_impl__lambda_da11243bc8d0ec6088f45955fb3b82a8__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_unsignedint_float_.size(),
                false,
                false,
                0x06C13841CD0D44B5,
                0xC19B8D5651C18A97 },
            { "std___Func_impl__lambda_e1e78b59aa2a660451ef6ed324ed15f0__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_unsignedint_float_",
                RE::VTABLE::std___Func_impl__lambda_e1e78b59aa2a660451ef6ed324ed15f0__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_unsignedint_float_.data(),
                RE::VTABLE::std___Func_impl__lambda_e1e78b59aa2a660451ef6ed324ed15f0__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_unsignedint_float_.size(),
                false,
                false,
                0x28CFB380D76744CD,
                0x73280AB063780689 },
            { "std___Func_impl__lambda_e4fda6aeb66b3da57169d17e0646ecc6__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                RE::VTABLE::std___Func_impl__lambda_e4fda6aeb66b3da57169d17e0646ecc6__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__.data(),
                RE::VTABLE::std___Func_impl__lambda_e4fda6aeb66b3da57169d17e0646ecc6__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__.size(),
                false,
                false,
                0x6BADEC62D59C7C66,
                0xB6A38A391EDA72E8 },
            { "std___Func_impl__lambda_e5160444bbbf3f7e492a93518625ff6e__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_BSScript__Object_",
                RE::VTABLE::std___Func_impl__lambda_e5160444bbbf3f7e492a93518625ff6e__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_BSScript__Object_.data(),
                RE::VTABLE::std___Func_impl__lambda_e5160444bbbf3f7e492a93518625ff6e__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_BSScript__Object_.size(),
                false,
                false,
                0x47EFBE6FBF4A94A7,
                0x4F98DFB3977BCB8C },
            { "std___Func_impl__lambda_e53e2dfdf6ed0c2ab87005fa9dbbe60e__BSTThreadScrapSTLAllocator_void__void_ExtraDataList_",
                RE::VTABLE::std___Func_impl__lambda_e53e2dfdf6ed0c2ab87005fa9dbbe60e__BSTThreadScrapSTLAllocator_void__void_ExtraDataList_.data(),
                RE::VTABLE::std___Func_impl__lambda_e53e2dfdf6ed0c2ab87005fa9dbbe60e__BSTThreadScrapSTLAllocator_void__void_ExtraDataList_.size(),
                false,
                false,
                0x9278F73ADDE9EEF4,
                0x7420FA11B74274DD },
            { "std___Func_impl__lambda_ef677c0df20d0fcf4c78ef59e904ae93__BSTThreadScrapSTLAllocator_void__void_ExtraDataList_",
                RE::VTABLE::std___Func_impl__lambda_ef677c0df20d0fcf4c78ef59e904ae93__BSTThreadScrapSTLAllocator_void__void_ExtraDataList_.data(),
                RE::VTABLE::std___Func_impl__lambda_ef677c0df20d0fcf4c78ef59e904ae93__BSTThreadScrapSTLAllocator_void__void_ExtraDataList_.size(),
                false,
                false,
                0x17C39FDEDE0228F3,
                0x4989B4A4092EA678 },
            { "std___Func_impl__lambda_f03ae36efa0165293925fdd557305a4e__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_BSScript__Object_",
                RE::VTABLE::std___Func_impl__lambda_f03ae36efa0165293925fdd557305a4e__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_BSScript__Object_.data(),
                RE::VTABLE::std___Func_impl__lambda_f03ae36efa0165293925fdd557305a4e__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_BSScript__Object_.size(),
                false,
                false,
                0x94EEFD503030E766,
                0x3FB3604D30CF49C6 },
            { "std___Func_impl__lambda_f6bd26ddceb840598640cf65f8effa1c__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__",
                RE::VTABLE::std___Func_impl__lambda_f6bd26ddceb840598640cf65f8effa1c__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__.data(),
                RE::VTABLE::std___Func_impl__lambda_f6bd26ddceb840598640cf65f8effa1c__BSTThreadScrapSTLAllocator_void__bool_BSScrapArray_BSScript__Variable__.size(),
                false,
                false,
                0x3E6319837DC17A0A,
                0xDA6B538B2D2D8B34 },
            { "std___Func_impl__lambda_fcbbb3b4fd739755f58a9a2d51b0535b__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_BSScript__Object_",
                RE::VTABLE::std___Func_impl__lambda_fcbbb3b4fd739755f58a9a2d51b0535b__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_BSScript__Object_.data(),
                RE::VTABLE::std___Func_impl__lambda_fcbbb3b4fd739755f58a9a2d51b0535b__BSTThreadScrapSTLAllocator_void__BSContainer__ForEachResult_BSScript__Object_.size(),
                false,
                false,
                0x1AB9D6BED0C84AD0,
                0x00AE344FBAAD8D5E },
            { "std___Func_impl_no_alloc__lambda_008fde1d84668ef9c1f829d801649a3a__void_BSPlatform__BNetResult_unsigned__int64_",
                RE::VTABLE::std___Func_impl_no_alloc__lambda_008fde1d84668ef9c1f829d801649a3a__void_BSPlatform__BNetResult_unsigned__int64_.data(),
                RE::VTABLE::std___Func_impl_no_alloc__lambda_008fde1d84668ef9c1f829d801649a3a__void_BSPlatform__BNetResult_unsigned__int64_.size(),
                false,
                false,
                0x89AC079B347D8678,
                0x89AC079B347D8678 },
            { "std___Func_impl_no_alloc__lambda_011e18ed6303dee988fa3bd3cbcd3f6c__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_"
              "BSTArrayHeapAllocator_const_",
                RE::VTABLE::
                    std___Func_impl_no_alloc__lambda_011e18ed6303dee988fa3bd3cbcd3f6c__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_
                        .data(),
                RE::VTABLE::
                    std___Func_impl_no_alloc__lambda_011e18ed6303dee988fa3bd3cbcd3f6c__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_
                        .size(),
                false,
                false,
                0x8A43EC70E201BF1A,
                0x8A43EC70E201BF1A },
            { "std___Func_impl_no_alloc__lambda_036154eed72d9c42e5223ffe217c5027__void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSUserContentconst_",
                RE::VTABLE::std___Func_impl_no_alloc__lambda_036154eed72d9c42e5223ffe217c5027__void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSUserContentconst_.data(),
                RE::VTABLE::std___Func_impl_no_alloc__lambda_036154eed72d9c42e5223ffe217c5027__void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSUserContentconst_.size(),
                false,
                false,
                0xA7409707B87AD14F,
                0xA7409707B87AD14F },
            { "std___Func_impl_no_alloc__lambda_04bc9a1c79420d36ffe38d26cfb5a23d__void_BSPlatform__BNetResult_unsigned__int64_",
                RE::VTABLE::std___Func_impl_no_alloc__lambda_04bc9a1c79420d36ffe38d26cfb5a23d__void_BSPlatform__BNetResult_unsigned__int64_.data(),
                RE::VTABLE::std___Func_impl_no_alloc__lambda_04bc9a1c79420d36ffe38d26cfb5a23d__void_BSPlatform__BNetResult_unsigned__int64_.size(),
                false,
                false,
                0x2ADC3DF12CA3D884,
                0x2ADC3DF12CA3D884 },
            { "std___Func_impl_no_alloc__lambda_04f36db2968287a0c0d9e7d195a436aa__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_"
              "BSTArrayHeapAllocator_const_",
                RE::VTABLE::
                    std___Func_impl_no_alloc__lambda_04f36db2968287a0c0d9e7d195a436aa__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_
                        .data(),
                RE::VTABLE::
                    std___Func_impl_no_alloc__lambda_04f36db2968287a0c0d9e7d195a436aa__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_
                        .size(),
                false,
                false,
                0x274BF37831213C6A,
                0x274BF37831213C6A },
            { "std___Func_impl_no_alloc__lambda_06ccc8604b61f2cd09364280ed33d423__void_BSPlatform__BNetResult_unsigned__int64_",
                RE::VTABLE::std___Func_impl_no_alloc__lambda_06ccc8604b61f2cd09364280ed33d423__void_BSPlatform__BNetResult_unsigned__int64_.data(),
                RE::VTABLE::std___Func_impl_no_alloc__lambda_06ccc8604b61f2cd09364280ed33d423__void_BSPlatform__BNetResult_unsigned__int64_.size(),
                false,
                false,
                0xCDF504E3D7559255,
                0x296196FC8E1CD1E1 },
            { "std___Func_impl_no_alloc__lambda_083c30257708d30f3b4e892262822c5d__void_BSPlatform__BNetResult_unsigned__int64_",
                RE::VTABLE::std___Func_impl_no_alloc__lambda_083c30257708d30f3b4e892262822c5d__void_BSPlatform__BNetResult_unsigned__int64_.data(),
                RE::VTABLE::std___Func_impl_no_alloc__lambda_083c30257708d30f3b4e892262822c5d__void_BSPlatform__BNetResult_unsigned__int64_.size(),
                false,
                false,
                0x4C402612071CC4EE,
                0x4C402612071CC4EE },
            { "std___Func_impl_no_alloc__lambda_0a603243aa86bc7d99aec086fc12477d__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_"
              "BSTArrayHeapAllocator_const_",
                RE::VTABLE::
                    std___Func_impl_no_alloc__lambda_0a603243aa86bc7d99aec086fc12477d__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_
                        .data(),
                RE::VTABLE::
                    std___Func_impl_no_alloc__lambda_0a603243aa86bc7d99aec086fc12477d__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_
                        .size(),
                false,
                false,
                0xC02AB9DB6A5A56C9,
                0xC02AB9DB6A5A56C9 },
            { "std___Func_impl_no_alloc__lambda_0c648407e70a9229a1b3ce9d97bcca04__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_"
              "BSTArrayHeapAllocator_const_",
                RE::VTABLE::
                    std___Func_impl_no_alloc__lambda_0c648407e70a9229a1b3ce9d97bcca04__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_
                        .data(),
                RE::VTABLE::
                    std___Func_impl_no_alloc__lambda_0c648407e70a9229a1b3ce9d97bcca04__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_
                        .size(),
                false,
                false,
                0xC0CFB8FA6180F4CB,
                0xC0CFB8FA6180F4CB },
            { "std___Func_impl_no_alloc__lambda_0cc9652def244a4093a71591aa9120e1__void_BSPlatform__BNetResult_unsigned__int64_",
                RE::VTABLE::std___Func_impl_no_alloc__lambda_0cc9652def244a4093a71591aa9120e1__void_BSPlatform__BNetResult_unsigned__int64_.data(),
                RE::VTABLE::std___Func_impl_no_alloc__lambda_0cc9652def244a4093a71591aa9120e1__void_BSPlatform__BNetResult_unsigned__int64_.size(),
                false,
                false,
                0x61EBAA53A5556592,
                0x61EBAA53A5556592 },
            { "std___Func_impl_no_alloc__lambda_0d571499518f8715e82f53b46306a92d__void_BSPlatform__BNetResult_unsigned__int64_",
                RE::VTABLE::std___Func_impl_no_alloc__lambda_0d571499518f8715e82f53b46306a92d__void_BSPlatform__BNetResult_unsigned__int64_.data(),
                RE::VTABLE::std___Func_impl_no_alloc__lambda_0d571499518f8715e82f53b46306a92d__void_BSPlatform__BNetResult_unsigned__int64_.size(),
                false,
                false,
                0x220015ACCB665880,
                0x220015ACCB665880 },
            { "std___Func_impl_no_alloc__lambda_0d647bc13e26d9419e3ed1db221128fc__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_"
              "BSTArrayHeapAllocator_const_",
                RE::VTABLE::
                    std___Func_impl_no_alloc__lambda_0d647bc13e26d9419e3ed1db221128fc__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_
                        .data(),
                RE::VTABLE::
                    std___Func_impl_no_alloc__lambda_0d647bc13e26d9419e3ed1db221128fc__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_
                        .size(),
                false,
                false,
                0x59438F4F6E904F2E,
                0x59438F4F6E904F2E },
            { "std___Func_impl_no_alloc__lambda_0e231cd8cf900bd09dcd943935073dd3__void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSContentId_",
                RE::VTABLE::std___Func_impl_no_alloc__lambda_0e231cd8cf900bd09dcd943935073dd3__void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSContentId_.data(),
                RE::VTABLE::std___Func_impl_no_alloc__lambda_0e231cd8cf900bd09dcd943935073dd3__void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSContentId_.size(),
                false,
                false,
                0x4475D366858ECE88,
                0x4475D366858ECE88 },
            { "std___Func_impl_no_alloc__lambda_144ffffc8e14915638c4e049017fbe02__void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSUserContentconst_",
                RE::VTABLE::std___Func_impl_no_alloc__lambda_144ffffc8e14915638c4e049017fbe02__void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSUserContentconst_.data(),
                RE::VTABLE::std___Func_impl_no_alloc__lambda_144ffffc8e14915638c4e049017fbe02__void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSUserContentconst_.size(),
                false,
                false,
                0x1EC8982C4D7AA82C,
                0x1EC8982C4D7AA82C },
            { "std___Func_impl_no_alloc__lambda_2282775779d2ceb8aa2957183e4abdd3__void_BSPlatform__BNetResult_unsigned__int64_charconst_",
                RE::VTABLE::std___Func_impl_no_alloc__lambda_2282775779d2ceb8aa2957183e4abdd3__void_BSPlatform__BNetResult_unsigned__int64_charconst_.data(),
                RE::VTABLE::std___Func_impl_no_alloc__lambda_2282775779d2ceb8aa2957183e4abdd3__void_BSPlatform__BNetResult_unsigned__int64_charconst_.size(),
                false,
                false,
                0xECDE1132D2A32095,
                0xECDE1132D2A32095 },
            { "std___Func_impl_no_alloc__lambda_22f0981d1513a8d820276f9cffe90da2__void_",
                RE::VTABLE::std___Func_impl_no_alloc__lambda_22f0981d1513a8d820276f9cffe90da2__void_.data(),
                RE::VTABLE::std___Func_impl_no_alloc__lambda_22f0981d1513a8d820276f9cffe90da2__void_.size(),
                false,
                false,
                0xAFAEBDCDB7E9DD2C,
                0xAFAEBDCDB7E9DD2C },
            { "std___Func_impl_no_alloc__lambda_23d324676b0d8e2ba7635d310c5354c1__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_"
              "BSTArrayHeapAllocator_const_",
                RE::VTABLE::
                    std___Func_impl_no_alloc__lambda_23d324676b0d8e2ba7635d310c5354c1__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_
                        .data(),
                RE::VTABLE::
                    std___Func_impl_no_alloc__lambda_23d324676b0d8e2ba7635d310c5354c1__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_
                        .size(),
                false,
                false,
                0x2E2AC2895CB88DED,
                0x2E2AC2895CB88DED },
            { "std___Func_impl_no_alloc__lambda_24101325cc54bf1cb4d42a0539f4477f__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContentCollection_"
              "BSTArrayHeapAllocator_const_",
                RE::VTABLE::
                    std___Func_impl_no_alloc__lambda_24101325cc54bf1cb4d42a0539f4477f__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContentCollection_BSTArrayHeapAllocator_const_
                        .data(),
                RE::VTABLE::
                    std___Func_impl_no_alloc__lambda_24101325cc54bf1cb4d42a0539f4477f__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContentCollection_BSTArrayHeapAllocator_const_
                        .size(),
                false,
                false,
                0x4E052678DCA2557A,
                0x4E052678DCA2557A },
            { "std___Func_impl_no_alloc__lambda_251388fb3230f29c41fffc8873556525__void_BSPlatform__BNetResult_unsigned__int64_",
                RE::VTABLE::std___Func_impl_no_alloc__lambda_251388fb3230f29c41fffc8873556525__void_BSPlatform__BNetResult_unsigned__int64_.data(),
                RE::VTABLE::std___Func_impl_no_alloc__lambda_251388fb3230f29c41fffc8873556525__void_BSPlatform__BNetResult_unsigned__int64_.size(),
                false,
                false,
                0x6B31D523994268D7,
                0x6B31D523994268D7 },
            { "std___Func_impl_no_alloc__lambda_26a0191fef85414916d1091214d41a12__void_BSPlatform__BNetResult_unsigned__int64_",
                RE::VTABLE::std___Func_impl_no_alloc__lambda_26a0191fef85414916d1091214d41a12__void_BSPlatform__BNetResult_unsigned__int64_.data(),
                RE::VTABLE::std___Func_impl_no_alloc__lambda_26a0191fef85414916d1091214d41a12__void_BSPlatform__BNetResult_unsigned__int64_.size(),
                false,
                false,
                0x42D6C871431C7E52,
                0x42D6C871431C7E52 },
            { "std___Func_impl_no_alloc__lambda_2fb3c22ae0ee0fad541140d4c38cbdaa__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_"
              "BSTArrayHeapAllocator_const_",
                RE::VTABLE::
                    std___Func_impl_no_alloc__lambda_2fb3c22ae0ee0fad541140d4c38cbdaa__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_
                        .data(),
                RE::VTABLE::
                    std___Func_impl_no_alloc__lambda_2fb3c22ae0ee0fad541140d4c38cbdaa__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_
                        .size(),
                false,
                false,
                0xAFC01516131BC436,
                0xAFC01516131BC436 },
            { "std___Func_impl_no_alloc__lambda_31775e06b920ad1b582539d24ced1364__void_BSPlatform__BNetResult_std__shared_ptr_unsignedchar__",
                RE::VTABLE::std___Func_impl_no_alloc__lambda_31775e06b920ad1b582539d24ced1364__void_BSPlatform__BNetResult_std__shared_ptr_unsignedchar__.data(),
                RE::VTABLE::std___Func_impl_no_alloc__lambda_31775e06b920ad1b582539d24ced1364__void_BSPlatform__BNetResult_std__shared_ptr_unsignedchar__.size(),
                false,
                false,
                0xC2A23156A1573B32,
                0xC2A23156A1573B32 },
            { "std___Func_impl_no_alloc__lambda_341b1c9d0e86cae838e573fdd1bf7c90__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_"
              "BSTArrayHeapAllocator_const_",
                RE::VTABLE::
                    std___Func_impl_no_alloc__lambda_341b1c9d0e86cae838e573fdd1bf7c90__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_
                        .data(),
                RE::VTABLE::
                    std___Func_impl_no_alloc__lambda_341b1c9d0e86cae838e573fdd1bf7c90__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_
                        .size(),
                false,
                false,
                0x9DA3A981DE6D1587,
                0x9DA3A981DE6D1587 },
            { "std___Func_impl_no_alloc__lambda_356e13d31b5385eb982268ef318f9b2c__void_BSPlatform__BNetResult_unsigned__int64_",
                RE::VTABLE::std___Func_impl_no_alloc__lambda_356e13d31b5385eb982268ef318f9b2c__void_BSPlatform__BNetResult_unsigned__int64_.data(),
                RE::VTABLE::std___Func_impl_no_alloc__lambda_356e13d31b5385eb982268ef318f9b2c__void_BSPlatform__BNetResult_unsigned__int64_.size(),
                false,
                false,
                0x359C1EFD31388001,
                0x359C1EFD31388001 },
            { "std___Func_impl_no_alloc__lambda_3f72cc610160381ccdd158818d8dba86__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_"
              "BSTArrayHeapAllocator_const_",
                RE::VTABLE::
                    std___Func_impl_no_alloc__lambda_3f72cc610160381ccdd158818d8dba86__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_
                        .data(),
                RE::VTABLE::
                    std___Func_impl_no_alloc__lambda_3f72cc610160381ccdd158818d8dba86__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_
                        .size(),
                false,
                false,
                0x8A1013FB7A2204D7,
                0x8A1013FB7A2204D7 },
            { "std___Func_impl_no_alloc__lambda_4184050498090430133fbc8cba7aea38__void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSUserContentconst_",
                RE::VTABLE::std___Func_impl_no_alloc__lambda_4184050498090430133fbc8cba7aea38__void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSUserContentconst_.data(),
                RE::VTABLE::std___Func_impl_no_alloc__lambda_4184050498090430133fbc8cba7aea38__void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSUserContentconst_.size(),
                false,
                false,
                0xFBDF28544C6E26A2,
                0xFBDF28544C6E26A2 },
            { "std___Func_impl_no_alloc__lambda_48f7f62bb71b9cf635717813a4b7f9af__void_BSPlatform__BNetResult_unsigned__int64_",
                RE::VTABLE::std___Func_impl_no_alloc__lambda_48f7f62bb71b9cf635717813a4b7f9af__void_BSPlatform__BNetResult_unsigned__int64_.data(),
                RE::VTABLE::std___Func_impl_no_alloc__lambda_48f7f62bb71b9cf635717813a4b7f9af__void_BSPlatform__BNetResult_unsigned__int64_.size(),
                false,
                false,
                0x088F691BD2BDC97A,
                0x088F691BD2BDC97A },
            { "std___Func_impl_no_alloc__lambda_49b3d363b60e5f92a362641f164455c3__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__ContentIdResolution_"
              "BSTArrayHeapAllocator_const_",
                RE::VTABLE::
                    std___Func_impl_no_alloc__lambda_49b3d363b60e5f92a362641f164455c3__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__ContentIdResolution_BSTArrayHeapAllocator_const_
                        .data(),
                RE::VTABLE::
                    std___Func_impl_no_alloc__lambda_49b3d363b60e5f92a362641f164455c3__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__ContentIdResolution_BSTArrayHeapAllocator_const_
                        .size(),
                false,
                false,
                0x6C35899580A037DA,
                0x6C35899580A037DA },
            { "std___Func_impl_no_alloc__lambda_4b7cf2aed8fefcef307916bb669dedaf__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_"
              "BSTArrayHeapAllocator_const_",
                RE::VTABLE::
                    std___Func_impl_no_alloc__lambda_4b7cf2aed8fefcef307916bb669dedaf__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_
                        .data(),
                RE::VTABLE::
                    std___Func_impl_no_alloc__lambda_4b7cf2aed8fefcef307916bb669dedaf__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_
                        .size(),
                false,
                false,
                0x631701003B21958B,
                0x631701003B21958B },
            { "std___Func_impl_no_alloc__lambda_4f8c87c30cb7e2da6aa980a61d31bbcb__void_BSPlatform__BNetResult_unsigned__int64_",
                RE::VTABLE::std___Func_impl_no_alloc__lambda_4f8c87c30cb7e2da6aa980a61d31bbcb__void_BSPlatform__BNetResult_unsigned__int64_.data(),
                RE::VTABLE::std___Func_impl_no_alloc__lambda_4f8c87c30cb7e2da6aa980a61d31bbcb__void_BSPlatform__BNetResult_unsigned__int64_.size(),
                false,
                false,
                0xF63D48CA3123C468,
                0xF63D48CA3123C468 },
            { "std___Func_impl_no_alloc__lambda_557b40f586b94fbf09a5bf079a199c6b__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_"
              "BSTArrayHeapAllocator_const_",
                RE::VTABLE::
                    std___Func_impl_no_alloc__lambda_557b40f586b94fbf09a5bf079a199c6b__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_
                        .data(),
                RE::VTABLE::
                    std___Func_impl_no_alloc__lambda_557b40f586b94fbf09a5bf079a199c6b__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_
                        .size(),
                false,
                false,
                0x21B8C59F9385467A,
                0x21B8C59F9385467A },
            { "std___Func_impl_no_alloc__lambda_558dbc05176e681898996975ea8f068c__void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSUserContentconst_",
                RE::VTABLE::std___Func_impl_no_alloc__lambda_558dbc05176e681898996975ea8f068c__void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSUserContentconst_.data(),
                RE::VTABLE::std___Func_impl_no_alloc__lambda_558dbc05176e681898996975ea8f068c__void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSUserContentconst_.size(),
                false,
                false,
                0xAAB53B82ED6E608B,
                0xAAB53B82ED6E608B },
            { "std___Func_impl_no_alloc__lambda_5745a6f5aa7c37155a76c02c085037fc__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_"
              "BSTArrayHeapAllocator_const_",
                RE::VTABLE::
                    std___Func_impl_no_alloc__lambda_5745a6f5aa7c37155a76c02c085037fc__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_
                        .data(),
                RE::VTABLE::
                    std___Func_impl_no_alloc__lambda_5745a6f5aa7c37155a76c02c085037fc__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_
                        .size(),
                false,
                false,
                0x4E418A1C73A78531,
                0x4E418A1C73A78531 },
            { "std___Func_impl_no_alloc__lambda_589b696ed2fa73e07b860838e0f4d99b__void_bps__client__BIEventClient__BulkEventsResult_",
                RE::VTABLE::std___Func_impl_no_alloc__lambda_589b696ed2fa73e07b860838e0f4d99b__void_bps__client__BIEventClient__BulkEventsResult_.data(),
                RE::VTABLE::std___Func_impl_no_alloc__lambda_589b696ed2fa73e07b860838e0f4d99b__void_bps__client__BIEventClient__BulkEventsResult_.size(),
                false,
                false,
                0xDB6FC6B403A57FA2,
                0xDB6FC6B403A57FA2 },
            { "std___Func_impl_no_alloc__lambda_5a67fc8c4a3697b97361d7f4604dcefc__void_BSPlatform__BNetResult_unsigned__int64_",
                RE::VTABLE::std___Func_impl_no_alloc__lambda_5a67fc8c4a3697b97361d7f4604dcefc__void_BSPlatform__BNetResult_unsigned__int64_.data(),
                RE::VTABLE::std___Func_impl_no_alloc__lambda_5a67fc8c4a3697b97361d7f4604dcefc__void_BSPlatform__BNetResult_unsigned__int64_.size(),
                false,
                false,
                0x53EAC35152361FC5,
                0x53EAC35152361FC5 },
            { "std___Func_impl_no_alloc__lambda_5a6d5e684335a9749d3ac5587cc8a2fd__void_BSPlatform__BNetResult_unsigned__int64_",
                RE::VTABLE::std___Func_impl_no_alloc__lambda_5a6d5e684335a9749d3ac5587cc8a2fd__void_BSPlatform__BNetResult_unsigned__int64_.data(),
                RE::VTABLE::std___Func_impl_no_alloc__lambda_5a6d5e684335a9749d3ac5587cc8a2fd__void_BSPlatform__BNetResult_unsigned__int64_.size(),
                false,
                false,
                0x5821FD173A75978A,
                0x5821FD173A75978A },
            { "std___Func_impl_no_alloc__lambda_5ac578ce8ceba394a085771ae82195a7__void_BSPlatform__BNetResult_unsigned__int64_",
                RE::VTABLE::std___Func_impl_no_alloc__lambda_5ac578ce8ceba394a085771ae82195a7__void_BSPlatform__BNetResult_unsigned__int64_.data(),
                RE::VTABLE::std___Func_impl_no_alloc__lambda_5ac578ce8ceba394a085771ae82195a7__void_BSPlatform__BNetResult_unsigned__int64_.size(),
                false,
                false,
                0x8EDB8B3FCA221BA8,
                0x6695FD0ED9DDF5AD },
            { "std___Func_impl_no_alloc__lambda_5bf28152be4cdf3664be1ebf94acd6a9__void_BSPlatform__BNetResult_std__shared_ptr_unsignedchar__",
                RE::VTABLE::std___Func_impl_no_alloc__lambda_5bf28152be4cdf3664be1ebf94acd6a9__void_BSPlatform__BNetResult_std__shared_ptr_unsignedchar__.data(),
                RE::VTABLE::std___Func_impl_no_alloc__lambda_5bf28152be4cdf3664be1ebf94acd6a9__void_BSPlatform__BNetResult_std__shared_ptr_unsignedchar__.size(),
                false,
                false,
                0xC58412243D57B775,
                0xC58412243D57B775 },
            { "std___Func_impl_no_alloc__lambda_656b621cf6ae8cbbc1a7618a10febb60__void_BSPlatform__BNetResult_unsigned__int64_",
                RE::VTABLE::std___Func_impl_no_alloc__lambda_656b621cf6ae8cbbc1a7618a10febb60__void_BSPlatform__BNetResult_unsigned__int64_.data(),
                RE::VTABLE::std___Func_impl_no_alloc__lambda_656b621cf6ae8cbbc1a7618a10febb60__void_BSPlatform__BNetResult_unsigned__int64_.size(),
                false,
                false,
                0x3CE707306174DFE4,
                0xCF48799D24CB5810 },
            { "std___Func_impl_no_alloc__lambda_6a0c3a393c69013088aad0e7095ccab0__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__ContentIdResolution_"
              "BSTArrayHeapAllocator_const_",
                RE::VTABLE::
                    std___Func_impl_no_alloc__lambda_6a0c3a393c69013088aad0e7095ccab0__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__ContentIdResolution_BSTArrayHeapAllocator_const_
                        .data(),
                RE::VTABLE::
                    std___Func_impl_no_alloc__lambda_6a0c3a393c69013088aad0e7095ccab0__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__ContentIdResolution_BSTArrayHeapAllocator_const_
                        .size(),
                false,
                false,
                0xF35567B64EE9B6A7,
                0xF35567B64EE9B6A7 },
            { "std___Func_impl_no_alloc__lambda_6ac90b518bffa21d659a446523df54bd__void_BSPlatform__BNetResult_unsigned__int64_",
                RE::VTABLE::std___Func_impl_no_alloc__lambda_6ac90b518bffa21d659a446523df54bd__void_BSPlatform__BNetResult_unsigned__int64_.data(),
                RE::VTABLE::std___Func_impl_no_alloc__lambda_6ac90b518bffa21d659a446523df54bd__void_BSPlatform__BNetResult_unsigned__int64_.size(),
                false,
                false,
                0x13EAC6B080033BD1,
                0x13EAC6B080033BD1 },
            { "std___Func_impl_no_alloc__lambda_74d989c5e6c5291c3c2a6d515570cb1b__void_BSPlatform__BNetResult_unsigned__int64_",
                RE::VTABLE::std___Func_impl_no_alloc__lambda_74d989c5e6c5291c3c2a6d515570cb1b__void_BSPlatform__BNetResult_unsigned__int64_.data(),
                RE::VTABLE::std___Func_impl_no_alloc__lambda_74d989c5e6c5291c3c2a6d515570cb1b__void_BSPlatform__BNetResult_unsigned__int64_.size(),
                false,
                false,
                0x4BB5E2550EDBC131,
                0x4BB5E2550EDBC131 },
            { "std___Func_impl_no_alloc__lambda_79b7d5fdb0dd2e4d2d9bae064ef3c72a__void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSUserContentCollectionconst_",
                RE::VTABLE::std___Func_impl_no_alloc__lambda_79b7d5fdb0dd2e4d2d9bae064ef3c72a__void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSUserContentCollectionconst_
                    .data(),
                RE::VTABLE::std___Func_impl_no_alloc__lambda_79b7d5fdb0dd2e4d2d9bae064ef3c72a__void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSUserContentCollectionconst_
                    .size(),
                false,
                false,
                0xE8E29A65E6672385,
                0xE8E29A65E6672385 },
            { "std___Func_impl_no_alloc__lambda_830e43bc1c5da115f8fd2b8b993d5848__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_"
              "BSTArrayHeapAllocator_const_",
                RE::VTABLE::
                    std___Func_impl_no_alloc__lambda_830e43bc1c5da115f8fd2b8b993d5848__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_
                        .data(),
                RE::VTABLE::
                    std___Func_impl_no_alloc__lambda_830e43bc1c5da115f8fd2b8b993d5848__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_
                        .size(),
                false,
                false,
                0x89BE4A1EE6DA1A96,
                0x89BE4A1EE6DA1A96 },
            { "std___Func_impl_no_alloc__lambda_85b754086fa1198379c27d253847d508__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_"
              "BSTArrayHeapAllocator_const_",
                RE::VTABLE::
                    std___Func_impl_no_alloc__lambda_85b754086fa1198379c27d253847d508__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_
                        .data(),
                RE::VTABLE::
                    std___Func_impl_no_alloc__lambda_85b754086fa1198379c27d253847d508__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_
                        .size(),
                false,
                false,
                0xD4B7CCDEE6BAA59D,
                0xD4B7CCDEE6BAA59D },
            { "std___Func_impl_no_alloc__lambda_8605220698b359760e63c3af1e046120__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_"
              "BSTArrayHeapAllocator_const_",
                RE::VTABLE::
                    std___Func_impl_no_alloc__lambda_8605220698b359760e63c3af1e046120__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_
                        .data(),
                RE::VTABLE::
                    std___Func_impl_no_alloc__lambda_8605220698b359760e63c3af1e046120__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_
                        .size(),
                false,
                false,
                0x6A1E98DDF5EA9C81,
                0x6A1E98DDF5EA9C81 },
            { "std___Func_impl_no_alloc__lambda_898c6c168e279f373b2c8ce5205111b5__void_BSPlatform__BNetResult_unsigned__int64_",
                RE::VTABLE::std___Func_impl_no_alloc__lambda_898c6c168e279f373b2c8ce5205111b5__void_BSPlatform__BNetResult_unsigned__int64_.data(),
                RE::VTABLE::std___Func_impl_no_alloc__lambda_898c6c168e279f373b2c8ce5205111b5__void_BSPlatform__BNetResult_unsigned__int64_.size(),
                false,
                false,
                0xF355DCC93DCED711,
                0xF355DCC93DCED711 },
            { "std___Func_impl_no_alloc__lambda_97bc35a1ba2ee23c2af7169581b29e77__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_"
              "BSTArrayHeapAllocator_const_",
                RE::VTABLE::
                    std___Func_impl_no_alloc__lambda_97bc35a1ba2ee23c2af7169581b29e77__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_
                        .data(),
                RE::VTABLE::
                    std___Func_impl_no_alloc__lambda_97bc35a1ba2ee23c2af7169581b29e77__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_
                        .size(),
                false,
                false,
                0xEA3FE26EE487C58F,
                0xEA3FE26EE487C58F },
            { "std___Func_impl_no_alloc__lambda_983460786c90069a37842147b2ff4c60__void_BSPlatform__BNetResult_unsigned__int64_charconst_",
                RE::VTABLE::std___Func_impl_no_alloc__lambda_983460786c90069a37842147b2ff4c60__void_BSPlatform__BNetResult_unsigned__int64_charconst_.data(),
                RE::VTABLE::std___Func_impl_no_alloc__lambda_983460786c90069a37842147b2ff4c60__void_BSPlatform__BNetResult_unsigned__int64_charconst_.size(),
                false,
                false,
                0x7BB11D6B3035D4D7,
                0x7BB11D6B3035D4D7 },
            { "std___Func_impl_no_alloc__lambda_9c9513acee83105d52dafa92ec70d9fe__void_BSPlatform__BNetResult_unsigned__int64_int_",
                RE::VTABLE::std___Func_impl_no_alloc__lambda_9c9513acee83105d52dafa92ec70d9fe__void_BSPlatform__BNetResult_unsigned__int64_int_.data(),
                RE::VTABLE::std___Func_impl_no_alloc__lambda_9c9513acee83105d52dafa92ec70d9fe__void_BSPlatform__BNetResult_unsigned__int64_int_.size(),
                false,
                false,
                0x4022045137EE436A,
                0xBABBE37BE8A3BB1E },
            { "std___Func_impl_no_alloc__lambda_a1ccfda597b38fb51a8b95f820d79bbc__void_void_",
                RE::VTABLE::std___Func_impl_no_alloc__lambda_a1ccfda597b38fb51a8b95f820d79bbc__void_void_.data(),
                RE::VTABLE::std___Func_impl_no_alloc__lambda_a1ccfda597b38fb51a8b95f820d79bbc__void_void_.size(),
                false,
                false,
                0xCD7381CD134B13B4,
                0xCD7381CD134B13B4 },
            { "std___Func_impl_no_alloc__lambda_a7a558bcbf84466d538f532fa9386187__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_"
              "BSTArrayHeapAllocator_const_",
                RE::VTABLE::
                    std___Func_impl_no_alloc__lambda_a7a558bcbf84466d538f532fa9386187__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_
                        .data(),
                RE::VTABLE::
                    std___Func_impl_no_alloc__lambda_a7a558bcbf84466d538f532fa9386187__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_
                        .size(),
                false,
                false,
                0xB11EED6E750FEAEE,
                0xB11EED6E750FEAEE },
            { "std___Func_impl_no_alloc__lambda_a7b519e40e2a05bcf6ef35a61fc14e64__void_bool_",
                RE::VTABLE::std___Func_impl_no_alloc__lambda_a7b519e40e2a05bcf6ef35a61fc14e64__void_bool_.data(),
                RE::VTABLE::std___Func_impl_no_alloc__lambda_a7b519e40e2a05bcf6ef35a61fc14e64__void_bool_.size(),
                false,
                false,
                0x39BD75A116E5C602,
                0x39BD75A116E5C602 },
            { "std___Func_impl_no_alloc__lambda_ab5efb8906332359f1bf97b10215fa1d__void_bps__client__BIEventClient__BulkEventsResult_",
                RE::VTABLE::std___Func_impl_no_alloc__lambda_ab5efb8906332359f1bf97b10215fa1d__void_bps__client__BIEventClient__BulkEventsResult_.data(),
                RE::VTABLE::std___Func_impl_no_alloc__lambda_ab5efb8906332359f1bf97b10215fa1d__void_bps__client__BIEventClient__BulkEventsResult_.size(),
                false,
                false,
                0x450FBDBCF8ACC63C,
                0x450FBDBCF8ACC63C },
            { "std___Func_impl_no_alloc__lambda_b2ed23b10d46bbc149572a2e7226f03f__void_BSPlatform__BNetResult_unsigned__int64_",
                RE::VTABLE::std___Func_impl_no_alloc__lambda_b2ed23b10d46bbc149572a2e7226f03f__void_BSPlatform__BNetResult_unsigned__int64_.data(),
                RE::VTABLE::std___Func_impl_no_alloc__lambda_b2ed23b10d46bbc149572a2e7226f03f__void_BSPlatform__BNetResult_unsigned__int64_.size(),
                false,
                false,
                0xB903C65C0F91876A,
                0xB903C65C0F91876A },
            { "std___Func_impl_no_alloc__lambda_b4c5b0b43adc9175cc4e5b0308e10dbd__void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSExternalServerStatusInfoconst_",
                RE::VTABLE::
                    std___Func_impl_no_alloc__lambda_b4c5b0b43adc9175cc4e5b0308e10dbd__void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSExternalServerStatusInfoconst_
                        .data(),
                RE::VTABLE::
                    std___Func_impl_no_alloc__lambda_b4c5b0b43adc9175cc4e5b0308e10dbd__void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSExternalServerStatusInfoconst_
                        .size(),
                false,
                false,
                0x79FC25D867A94E07,
                0x79FC25D867A94E07 },
            { "std___Func_impl_no_alloc__lambda_bd4587c5bcdedc284e65124eb2a89b37__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_"
              "BSTArrayHeapAllocator_const_",
                RE::VTABLE::
                    std___Func_impl_no_alloc__lambda_bd4587c5bcdedc284e65124eb2a89b37__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_
                        .data(),
                RE::VTABLE::
                    std___Func_impl_no_alloc__lambda_bd4587c5bcdedc284e65124eb2a89b37__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_
                        .size(),
                false,
                false,
                0x3D71E043848D2358,
                0x3D71E043848D2358 },
            { "std___Func_impl_no_alloc__lambda_bdc90a1f2ded0bb10cb0ca84e1e02309__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_"
              "BSTArrayHeapAllocator_const_",
                RE::VTABLE::
                    std___Func_impl_no_alloc__lambda_bdc90a1f2ded0bb10cb0ca84e1e02309__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_
                        .data(),
                RE::VTABLE::
                    std___Func_impl_no_alloc__lambda_bdc90a1f2ded0bb10cb0ca84e1e02309__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_
                        .size(),
                false,
                false,
                0x2C3135DCD41C97AD,
                0x2C3135DCD41C97AD },
            { "std___Func_impl_no_alloc__lambda_bf6fca9bd34847c8454f6faee1131438__void_",
                RE::VTABLE::std___Func_impl_no_alloc__lambda_bf6fca9bd34847c8454f6faee1131438__void_.data(),
                RE::VTABLE::std___Func_impl_no_alloc__lambda_bf6fca9bd34847c8454f6faee1131438__void_.size(),
                false,
                false,
                0x00DA8E3E1C95CCCA,
                0x00DA8E3E1C95CCCA },
            { "std___Func_impl_no_alloc__lambda_bfb1ab4e1b67fe4917494ce948904dda__void_BSPlatform__BNetResult_unsigned__int64_",
                RE::VTABLE::std___Func_impl_no_alloc__lambda_bfb1ab4e1b67fe4917494ce948904dda__void_BSPlatform__BNetResult_unsigned__int64_.data(),
                RE::VTABLE::std___Func_impl_no_alloc__lambda_bfb1ab4e1b67fe4917494ce948904dda__void_BSPlatform__BNetResult_unsigned__int64_.size(),
                false,
                false,
                0xC213D57B4EBF3F29,
                0xC213D57B4EBF3F29 },
            { "std___Func_impl_no_alloc__lambda_c4992977bc83d23dd7ddc83777ebf0f9__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_"
              "BSTArrayHeapAllocator_const_",
                RE::VTABLE::
                    std___Func_impl_no_alloc__lambda_c4992977bc83d23dd7ddc83777ebf0f9__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_
                        .data(),
                RE::VTABLE::
                    std___Func_impl_no_alloc__lambda_c4992977bc83d23dd7ddc83777ebf0f9__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_
                        .size(),
                false,
                false,
                0x0706065B2653DCE6,
                0x0706065B2653DCE6 },
            { "std___Func_impl_no_alloc__lambda_ca385279841a02d7bffb4b6fcea423c0__void_BSPlatform__BNetResult_unsigned__int64_",
                RE::VTABLE::std___Func_impl_no_alloc__lambda_ca385279841a02d7bffb4b6fcea423c0__void_BSPlatform__BNetResult_unsigned__int64_.data(),
                RE::VTABLE::std___Func_impl_no_alloc__lambda_ca385279841a02d7bffb4b6fcea423c0__void_BSPlatform__BNetResult_unsigned__int64_.size(),
                false,
                false,
                0x1A5A20F256E69114,
                0x1A5A20F256E69114 },
            { "std___Func_impl_no_alloc__lambda_ccdee52e23905567280fdb6afe3f9ae6__void_BSPlatform__BNetResult_unsigned__int64_",
                RE::VTABLE::std___Func_impl_no_alloc__lambda_ccdee52e23905567280fdb6afe3f9ae6__void_BSPlatform__BNetResult_unsigned__int64_.data(),
                RE::VTABLE::std___Func_impl_no_alloc__lambda_ccdee52e23905567280fdb6afe3f9ae6__void_BSPlatform__BNetResult_unsigned__int64_.size(),
                false,
                false,
                0x0DBC1EEB7A39E96B,
                0x0DBC1EEB7A39E96B },
            { "std___Func_impl_no_alloc__lambda_d07cb6c2f5ce4c327a90d2b0288f0754__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_"
              "BSTArrayHeapAllocator_const_",
                RE::VTABLE::
                    std___Func_impl_no_alloc__lambda_d07cb6c2f5ce4c327a90d2b0288f0754__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_
                        .data(),
                RE::VTABLE::
                    std___Func_impl_no_alloc__lambda_d07cb6c2f5ce4c327a90d2b0288f0754__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_
                        .size(),
                false,
                false,
                0xE5367A58072F101E,
                0xE5367A58072F101E },
            { "std___Func_impl_no_alloc__lambda_d2c774bcda7859add07b8ed7e6680145__void_BSPlatform__BNetResult_unsigned__int64_",
                RE::VTABLE::std___Func_impl_no_alloc__lambda_d2c774bcda7859add07b8ed7e6680145__void_BSPlatform__BNetResult_unsigned__int64_.data(),
                RE::VTABLE::std___Func_impl_no_alloc__lambda_d2c774bcda7859add07b8ed7e6680145__void_BSPlatform__BNetResult_unsigned__int64_.size(),
                false,
                false,
                0x99E6D3A876DEB42D,
                0x99E6D3A876DEB42D },
            { "std___Func_impl_no_alloc__lambda_d72033449d9173136745a0e5ecb5b47c__void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSUserContentconst_",
                RE::VTABLE::std___Func_impl_no_alloc__lambda_d72033449d9173136745a0e5ecb5b47c__void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSUserContentconst_.data(),
                RE::VTABLE::std___Func_impl_no_alloc__lambda_d72033449d9173136745a0e5ecb5b47c__void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSUserContentconst_.size(),
                false,
                false,
                0x8ADC7AED95CFCA0A,
                0x8ADC7AED95CFCA0A },
            { "std___Func_impl_no_alloc__lambda_d7cc8a6cdaf1b55bd6617ea9734c8fc7__void_",
                RE::VTABLE::std___Func_impl_no_alloc__lambda_d7cc8a6cdaf1b55bd6617ea9734c8fc7__void_.data(),
                RE::VTABLE::std___Func_impl_no_alloc__lambda_d7cc8a6cdaf1b55bd6617ea9734c8fc7__void_.size(),
                false,
                false,
                0x49A3061D03CABEA0,
                0xC69BBAE4C38B609F },
            { "std___Func_impl_no_alloc__lambda_d9e02414e44a94b65e1e25b47f6a7105__void_BSPlatform__BNetResult_unsigned__int64_",
                RE::VTABLE::std___Func_impl_no_alloc__lambda_d9e02414e44a94b65e1e25b47f6a7105__void_BSPlatform__BNetResult_unsigned__int64_.data(),
                RE::VTABLE::std___Func_impl_no_alloc__lambda_d9e02414e44a94b65e1e25b47f6a7105__void_BSPlatform__BNetResult_unsigned__int64_.size(),
                false,
                false,
                0x948C6A17B91059F4,
                0x9B25284786842EB4 },
            { "std___Func_impl_no_alloc__lambda_dcc72c94beace030fae718713f8d3938__void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSUserContentconst_",
                RE::VTABLE::std___Func_impl_no_alloc__lambda_dcc72c94beace030fae718713f8d3938__void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSUserContentconst_.data(),
                RE::VTABLE::std___Func_impl_no_alloc__lambda_dcc72c94beace030fae718713f8d3938__void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSUserContentconst_.size(),
                false,
                false,
                0x15EB89910D1A89C8,
                0x15EB89910D1A89C8 },
            { "std___Func_impl_no_alloc__lambda_e646e131293167726b75a58790a76ead__void_bps__client__BIEventClient__CreateSessionResult_",
                RE::VTABLE::std___Func_impl_no_alloc__lambda_e646e131293167726b75a58790a76ead__void_bps__client__BIEventClient__CreateSessionResult_.data(),
                RE::VTABLE::std___Func_impl_no_alloc__lambda_e646e131293167726b75a58790a76ead__void_bps__client__BIEventClient__CreateSessionResult_.size(),
                false,
                false,
                0xB460D72BA582D1AC,
                0xB460D72BA582D1AC },
            { "std___Func_impl_no_alloc__lambda_e6c73e78bebc5eef6f32d9f780dca163__void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSUserContentconst_",
                RE::VTABLE::std___Func_impl_no_alloc__lambda_e6c73e78bebc5eef6f32d9f780dca163__void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSUserContentconst_.data(),
                RE::VTABLE::std___Func_impl_no_alloc__lambda_e6c73e78bebc5eef6f32d9f780dca163__void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSUserContentconst_.size(),
                false,
                false,
                0xEF89014A7D7E7B1C,
                0xEF89014A7D7E7B1C },
            { "std___Func_impl_no_alloc__lambda_eb57f6243b870ea53db33c15a455940e__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_"
              "BSTArrayHeapAllocator_const_",
                RE::VTABLE::
                    std___Func_impl_no_alloc__lambda_eb57f6243b870ea53db33c15a455940e__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_
                        .data(),
                RE::VTABLE::
                    std___Func_impl_no_alloc__lambda_eb57f6243b870ea53db33c15a455940e__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_
                        .size(),
                false,
                false,
                0xE719C24944360858,
                0xE719C24944360858 },
            { "std___Func_impl_no_alloc__lambda_ed12f3f97c740fc4efe6fbad43373cdf__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_"
              "BSTArrayHeapAllocator_const_",
                RE::VTABLE::
                    std___Func_impl_no_alloc__lambda_ed12f3f97c740fc4efe6fbad43373cdf__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_
                        .data(),
                RE::VTABLE::
                    std___Func_impl_no_alloc__lambda_ed12f3f97c740fc4efe6fbad43373cdf__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_
                        .size(),
                false,
                false,
                0x5866FBDED83B5CED,
                0x5866FBDED83B5CED },
            { "std___Func_impl_no_alloc__lambda_f0df72efa3b74284f064342daac2cf7c__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_"
              "BSTArrayHeapAllocator_const_",
                RE::VTABLE::
                    std___Func_impl_no_alloc__lambda_f0df72efa3b74284f064342daac2cf7c__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_
                        .data(),
                RE::VTABLE::
                    std___Func_impl_no_alloc__lambda_f0df72efa3b74284f064342daac2cf7c__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_
                        .size(),
                false,
                false,
                0xDE281C74DF0BDBD5,
                0xDE281C74DF0BDBD5 },
            { "std___Func_impl_no_alloc__lambda_f2a8230235878cd03857530120e35eb2__void_BSPlatform__BNetResult_unsigned__int64_",
                RE::VTABLE::std___Func_impl_no_alloc__lambda_f2a8230235878cd03857530120e35eb2__void_BSPlatform__BNetResult_unsigned__int64_.data(),
                RE::VTABLE::std___Func_impl_no_alloc__lambda_f2a8230235878cd03857530120e35eb2__void_BSPlatform__BNetResult_unsigned__int64_.size(),
                false,
                false,
                0x22E16E71997FDFE6,
                0x22E16E71997FDFE6 },
            { "std___Func_impl_no_alloc__lambda_f3458bcf960f29d5e9af3c96a2edac0e__void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSUserContentconst_",
                RE::VTABLE::std___Func_impl_no_alloc__lambda_f3458bcf960f29d5e9af3c96a2edac0e__void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSUserContentconst_.data(),
                RE::VTABLE::std___Func_impl_no_alloc__lambda_f3458bcf960f29d5e9af3c96a2edac0e__void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSUserContentconst_.size(),
                false,
                false,
                0xC215990B826F858B,
                0xC215990B826F858B },
            { "std___Func_impl_no_alloc__lambda_f67d2e4b9f179e0a530f70aea2df6d2f__void_bool_",
                RE::VTABLE::std___Func_impl_no_alloc__lambda_f67d2e4b9f179e0a530f70aea2df6d2f__void_bool_.data(),
                RE::VTABLE::std___Func_impl_no_alloc__lambda_f67d2e4b9f179e0a530f70aea2df6d2f__void_bool_.size(),
                false,
                false,
                0xCBB52F50385CF1CE,
                0xCBB52F50385CF1CE },
            { "std___Func_impl_no_alloc__lambda_f9fed838dd5c57d1ab73ed7dfab6f2b4__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_"
              "BSTArrayHeapAllocator_const_",
                RE::VTABLE::std___Func_impl_no_alloc__lambda_f9fed838dd5c57d1ab73ed7dfab6f2b4__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_
                    .data(),
                RE::VTABLE::
                    std___Func_impl_no_alloc__lambda_f9fed838dd5c57d1ab73ed7dfab6f2b4__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_
                        .size(),
                false,
                false,
                0x3E1DBB36742A74E7,
                0x3E1DBB36742A74E7 },
            { "std___Func_impl_no_alloc__lambda_ff26ef2c8de59f0e95bcb7d77631d366__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_"
              "BSTArrayHeapAllocator_const_",
                RE::VTABLE::
                    std___Func_impl_no_alloc__lambda_ff26ef2c8de59f0e95bcb7d77631d366__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_
                        .data(),
                RE::VTABLE::
                    std___Func_impl_no_alloc__lambda_ff26ef2c8de59f0e95bcb7d77631d366__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContent_BSTArrayHeapAllocator_const_
                        .size(),
                false,
                false,
                0xB825F7FC099CE6E8,
                0xB825F7FC099CE6E8 },
            { "std___Func_impl_no_alloc_bool___TextureCreator__createTask__bool_TextureCreator__createTask_",
                RE::VTABLE::std___Func_impl_no_alloc_bool___TextureCreator__createTask__bool_TextureCreator__createTask_.data(),
                RE::VTABLE::std___Func_impl_no_alloc_bool___TextureCreator__createTask__bool_TextureCreator__createTask_.size(),
                false,
                false,
                0xF240D0CF35FB3109,
                0xF240D0CF35FB3109 },
            { "std___Func_impl_no_alloc_std___Binder_std___Unforced_bool_SearchPage____void__SearchPage__void_",
                RE::VTABLE::std___Func_impl_no_alloc_std___Binder_std___Unforced_bool_SearchPage____void__SearchPage__void_.data(),
                RE::VTABLE::std___Func_impl_no_alloc_std___Binder_std___Unforced_bool_SearchPage____void__SearchPage__void_.size(),
                false,
                false,
                0x5EC027C30FEC22D1,
                0x5EC027C30FEC22D1 },
            { "std___Func_impl_no_alloc_std___Binder_std___Unforced_void_DownloadProgressBar____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__"
              "MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__DownloadProgressBar_std___Ph_1_const_"
              "std___Ph_2_const_std___Ph_3_const__void_MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_"
              "MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT_",
                RE::VTABLE::
                    std___Func_impl_no_alloc_std___Binder_std___Unforced_void_DownloadProgressBar____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__DownloadProgressBar_std___Ph_1_const_std___Ph_2_const_std___Ph_3_const__void_MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT_
                        .data(),
                RE::VTABLE::
                    std___Func_impl_no_alloc_std___Binder_std___Unforced_void_DownloadProgressBar____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__DownloadProgressBar_std___Ph_1_const_std___Ph_2_const_std___Ph_3_const__void_MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT_
                        .size(),
                false,
                false,
                0x5E125B5257BA9981,
                0x5E125B5257BA9981 },
            { "std___Func_impl_no_alloc_std___Binder_std___Unforced_void_DownloadingPopUp____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__"
              "MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__DownloadingPopUp_std___Ph_1_const_"
              "std___Ph_2_const_std___Ph_3_const__void_MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_"
              "MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT_",
                RE::VTABLE::
                    std___Func_impl_no_alloc_std___Binder_std___Unforced_void_DownloadingPopUp____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__DownloadingPopUp_std___Ph_1_const_std___Ph_2_const_std___Ph_3_const__void_MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT_
                        .data(),
                RE::VTABLE::
                    std___Func_impl_no_alloc_std___Binder_std___Unforced_void_DownloadingPopUp____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__DownloadingPopUp_std___Ph_1_const_std___Ph_2_const_std___Ph_3_const__void_MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT_
                        .size(),
                false,
                false,
                0xB431A82D0B501C4B,
                0xB431A82D0B501C4B },
            { "std___Func_impl_no_alloc_std___Binder_std___Unforced_void_FilterSideBar____void__FilterSideBar__void_",
                RE::VTABLE::std___Func_impl_no_alloc_std___Binder_std___Unforced_void_FilterSideBar____void__FilterSideBar__void_.data(),
                RE::VTABLE::std___Func_impl_no_alloc_std___Binder_std___Unforced_void_FilterSideBar____void__FilterSideBar__void_.size(),
                false,
                false,
                0x575F8AF9EF212A25,
                0x575F8AF9EF212A25 },
            { "std___Func_impl_no_alloc_std___Binder_std___Unforced_void_LoadOrderArchive____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__"
              "MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__LoadOrderArchive_std___Ph_1_const_"
              "std___Ph_2_const_std___Ph_3_const__void_MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_"
              "MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT_",
                RE::VTABLE::
                    std___Func_impl_no_alloc_std___Binder_std___Unforced_void_LoadOrderArchive____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__LoadOrderArchive_std___Ph_1_const_std___Ph_2_const_std___Ph_3_const__void_MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT_
                        .data(),
                RE::VTABLE::
                    std___Func_impl_no_alloc_std___Binder_std___Unforced_void_LoadOrderArchive____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__LoadOrderArchive_std___Ph_1_const_std___Ph_2_const_std___Ph_3_const__void_MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT_
                        .size(),
                false,
                false,
                0xCF4B2DB6D0FBEE6F,
                0xCF4B2DB6D0FBEE6F },
            { "std___Func_impl_no_alloc_std___Binder_std___Unforced_void_LoadOrderArchive____void__LoadOrderArchive__void_",
                RE::VTABLE::std___Func_impl_no_alloc_std___Binder_std___Unforced_void_LoadOrderArchive____void__LoadOrderArchive__void_.data(),
                RE::VTABLE::std___Func_impl_no_alloc_std___Binder_std___Unforced_void_LoadOrderArchive____void__LoadOrderArchive__void_.size(),
                false,
                false,
                0xA28868A50B4855B7,
                0xA28868A50B4855B7 },
            { "std___Func_impl_no_alloc_std___Binder_std___Unforced_void_LoadOrderBox____void__LoadOrderBox__void_",
                RE::VTABLE::std___Func_impl_no_alloc_std___Binder_std___Unforced_void_LoadOrderBox____void__LoadOrderBox__void_.data(),
                RE::VTABLE::std___Func_impl_no_alloc_std___Binder_std___Unforced_void_LoadOrderBox____void__LoadOrderBox__void_.size(),
                false,
                false,
                0xD42001C55461640C,
                0xD42001C55461640C },
            { "std___Func_impl_no_alloc_std___Binder_std___Unforced_void_LoadOrder____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__"
              "MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__LoadOrder_std___Ph_1_const_std___Ph_"
              "2_const_std___Ph_3_const__void_MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__"
              "MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT_",
                RE::VTABLE::
                    std___Func_impl_no_alloc_std___Binder_std___Unforced_void_LoadOrder____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__LoadOrder_std___Ph_1_const_std___Ph_2_const_std___Ph_3_const__void_MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT_
                        .data(),
                RE::VTABLE::
                    std___Func_impl_no_alloc_std___Binder_std___Unforced_void_LoadOrder____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__LoadOrder_std___Ph_1_const_std___Ph_2_const_std___Ph_3_const__void_MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT_
                        .size(),
                false,
                false,
                0x7EA28F1538A51726,
                0x7EA28F1538A51726 },
            { "std___Func_impl_no_alloc_std___Binder_std___Unforced_void_LoadOrder____void__LoadOrder__void_",
                RE::VTABLE::std___Func_impl_no_alloc_std___Binder_std___Unforced_void_LoadOrder____void__LoadOrder__void_.data(),
                RE::VTABLE::std___Func_impl_no_alloc_std___Binder_std___Unforced_void_LoadOrder____void__LoadOrder__void_.size(),
                false,
                false,
                0x03CD62FDC7A92137,
                0x03CD62FDC7A92137 },
            { "std___Func_impl_no_alloc_std___Binder_std___Unforced_void_MissingContent____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__"
              "MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__MissingContent_std___Ph_1_const_std__"
              "_Ph_2_const_std___Ph_3_const__void_MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__"
              "MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT_",
                RE::VTABLE::
                    std___Func_impl_no_alloc_std___Binder_std___Unforced_void_MissingContent____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__MissingContent_std___Ph_1_const_std___Ph_2_const_std___Ph_3_const__void_MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT_
                        .data(),
                RE::VTABLE::
                    std___Func_impl_no_alloc_std___Binder_std___Unforced_void_MissingContent____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__MissingContent_std___Ph_1_const_std___Ph_2_const_std___Ph_3_const__void_MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT_
                        .size(),
                false,
                false,
                0x926BB1D6DE287E46,
                0x926BB1D6DE287E46 },
            { "std___Func_impl_no_alloc_std___Binder_std___Unforced_void_OfflineLoadOrder____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__"
              "MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__OfflineLoadOrder_std___Ph_1_const_"
              "std___Ph_2_const_std___Ph_3_const__void_MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_"
              "MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT_",
                RE::VTABLE::
                    std___Func_impl_no_alloc_std___Binder_std___Unforced_void_OfflineLoadOrder____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__OfflineLoadOrder_std___Ph_1_const_std___Ph_2_const_std___Ph_3_const__void_MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT_
                        .data(),
                RE::VTABLE::
                    std___Func_impl_no_alloc_std___Binder_std___Unforced_void_OfflineLoadOrder____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__OfflineLoadOrder_std___Ph_1_const_std___Ph_2_const_std___Ph_3_const__void_MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT_
                        .size(),
                false,
                false,
                0xCE241EDA871DE4D0,
                0xCE241EDA871DE4D0 },
            { "std___Func_impl_no_alloc_std___Binder_std___Unforced_void_OfflineLoadOrder____void__OfflineLoadOrder__void_",
                RE::VTABLE::std___Func_impl_no_alloc_std___Binder_std___Unforced_void_OfflineLoadOrder____void__OfflineLoadOrder__void_.data(),
                RE::VTABLE::std___Func_impl_no_alloc_std___Binder_std___Unforced_void_OfflineLoadOrder____void__OfflineLoadOrder__void_.size(),
                false,
                false,
                0x620155918ED88084,
                0x620155918ED88084 },
            { "std___Func_impl_no_alloc_std___Binder_std___Unforced_void_Options____void__Options__void_",
                RE::VTABLE::std___Func_impl_no_alloc_std___Binder_std___Unforced_void_Options____void__Options__void_.data(),
                RE::VTABLE::std___Func_impl_no_alloc_std___Binder_std___Unforced_void_Options____void__Options__void_.size(),
                false,
                false,
                0xF329689432DA43F4,
                0xF329689432DA43F4 },
            { "std___Func_impl_no_alloc_std___Binder_std___Unforced_void_SearchPage____void__SearchPage__void_",
                RE::VTABLE::std___Func_impl_no_alloc_std___Binder_std___Unforced_void_SearchPage____void__SearchPage__void_.data(),
                RE::VTABLE::std___Func_impl_no_alloc_std___Binder_std___Unforced_void_SearchPage____void__SearchPage__void_.size(),
                false,
                false,
                0xF327359AD496C182,
                0xF327359AD496C182 },
            { "std___Func_impl_no_alloc_std___Binder_std___Unforced_void_SearchResultsPage____void__SearchResultsPage__void_",
                RE::VTABLE::std___Func_impl_no_alloc_std___Binder_std___Unforced_void_SearchResultsPage____void__SearchResultsPage__void_.data(),
                RE::VTABLE::std___Func_impl_no_alloc_std___Binder_std___Unforced_void_SearchResultsPage____void__SearchResultsPage__void_.size(),
                false,
                false,
                0xC0743C1E685358D2,
                0xC0743C1E685358D2 },
            { "std___Func_impl_no_alloc_std___Binder_std___Unforced_void_SideBar____void__SideBar__void_",
                RE::VTABLE::std___Func_impl_no_alloc_std___Binder_std___Unforced_void_SideBar____void__SideBar__void_.data(),
                RE::VTABLE::std___Func_impl_no_alloc_std___Binder_std___Unforced_void_SideBar____void__SideBar__void_.size(),
                false,
                false,
                0x8920A0D8F1FE1203,
                0x8920A0D8F1FE1203 },
            { "std___Func_impl_no_alloc_std___Binder_std___Unforced_void_StorageSpaceBar____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__"
              "MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__StorageSpaceBar_std___Ph_1_const_std_"
              "__Ph_2_const_std___Ph_3_const__void_MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__"
              "MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT_",
                RE::VTABLE::
                    std___Func_impl_no_alloc_std___Binder_std___Unforced_void_StorageSpaceBar____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__StorageSpaceBar_std___Ph_1_const_std___Ph_2_const_std___Ph_3_const__void_MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT_
                        .data(),
                RE::VTABLE::
                    std___Func_impl_no_alloc_std___Binder_std___Unforced_void_StorageSpaceBar____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__StorageSpaceBar_std___Ph_1_const_std___Ph_2_const_std___Ph_3_const__void_MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT_
                        .size(),
                false,
                false,
                0x6AFC20F8316D3E04,
                0x6AFC20F8316D3E04 },
            { "std___Func_impl_no_alloc_std___Binder_std___Unforced_void_UI_Gallery____void__UI_Gallery__void_",
                RE::VTABLE::std___Func_impl_no_alloc_std___Binder_std___Unforced_void_UI_Gallery____void__UI_Gallery__void_.data(),
                RE::VTABLE::std___Func_impl_no_alloc_std___Binder_std___Unforced_void_UI_Gallery____void__UI_Gallery__void_.size(),
                false,
                false,
                0xEDFDDA09DB2AA462,
                0xEDFDDA09DB2AA462 },
            { "std___Func_impl_no_alloc_std___Binder_std___Unforced_void_UI_Manager____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__"
              "MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__UI_Manager_std___Ph_1_const_std___Ph_"
              "2_const_std___Ph_3_const__void_MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__"
              "MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT_",
                RE::VTABLE::
                    std___Func_impl_no_alloc_std___Binder_std___Unforced_void_UI_Manager____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__UI_Manager_std___Ph_1_const_std___Ph_2_const_std___Ph_3_const__void_MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT_
                        .data(),
                RE::VTABLE::
                    std___Func_impl_no_alloc_std___Binder_std___Unforced_void_UI_Manager____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__UI_Manager_std___Ph_1_const_std___Ph_2_const_std___Ph_3_const__void_MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT_
                        .size(),
                false,
                false,
                0xF1C7B3F10A4BA910,
                0xF1C7B3F10A4BA910 },
            { "std___Func_impl_no_alloc_std___Binder_std___Unforced_void_UI_Manager____void__UI_Manager__void_",
                RE::VTABLE::std___Func_impl_no_alloc_std___Binder_std___Unforced_void_UI_Manager____void__UI_Manager__void_.data(),
                RE::VTABLE::std___Func_impl_no_alloc_std___Binder_std___Unforced_void_UI_Manager____void__UI_Manager__void_.size(),
                false,
                false,
                0x8CB05230F4E78D37,
                0x8CB05230F4E78D37 },
            { "std___Func_impl_no_alloc_std___Binder_std___Unforced_void_UI_ScrollingBannerList____void__UI_ScrollingBannerList__void_",
                RE::VTABLE::std___Func_impl_no_alloc_std___Binder_std___Unforced_void_UI_ScrollingBannerList____void__UI_ScrollingBannerList__void_.data(),
                RE::VTABLE::std___Func_impl_no_alloc_std___Binder_std___Unforced_void_UI_ScrollingBannerList____void__UI_ScrollingBannerList__void_.size(),
                false,
                false,
                0x5EE5E1A1AC44732D,
                0x5EE5E1A1AC44732D },
            { "std___Func_impl_no_alloc_std___Binder_std___Unforced_void_UI_ScrollingList____void__UI_ScrollingList__void_",
                RE::VTABLE::std___Func_impl_no_alloc_std___Binder_std___Unforced_void_UI_ScrollingList____void__UI_ScrollingList__void_.data(),
                RE::VTABLE::std___Func_impl_no_alloc_std___Binder_std___Unforced_void_UI_ScrollingList____void__UI_ScrollingList__void_.size(),
                false,
                false,
                0xA91C6F244076971F,
                0xA91C6F244076971F },
            { "std___Func_impl_no_alloc_std___Binder_std___Unforced_void_UI_bottomBar____void__UI_bottomBar__void_",
                RE::VTABLE::std___Func_impl_no_alloc_std___Binder_std___Unforced_void_UI_bottomBar____void__UI_bottomBar__void_.data(),
                RE::VTABLE::std___Func_impl_no_alloc_std___Binder_std___Unforced_void_UI_bottomBar____void__UI_bottomBar__void_.size(),
                false,
                false,
                0x54225E8CD1B8D483,
                0x54225E8CD1B8D483 },
            { "std___Func_impl_no_alloc_std___Binder_std___Unforced_void_UI_detailsPage____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__"
              "MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__UI_detailsPage_std___Ph_1_const_std__"
              "_Ph_2_const_std___Ph_3_const__void_MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__"
              "MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT_",
                RE::VTABLE::
                    std___Func_impl_no_alloc_std___Binder_std___Unforced_void_UI_detailsPage____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__UI_detailsPage_std___Ph_1_const_std___Ph_2_const_std___Ph_3_const__void_MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT_
                        .data(),
                RE::VTABLE::
                    std___Func_impl_no_alloc_std___Binder_std___Unforced_void_UI_detailsPage____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__UI_detailsPage_std___Ph_1_const_std___Ph_2_const_std___Ph_3_const__void_MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT_
                        .size(),
                false,
                false,
                0x778F5B146AF5AE67,
                0x778F5B146AF5AE67 },
            { "std___Func_impl_no_alloc_std___Binder_std___Unforced_void_UI_detailsPage____void__UI_detailsPage__void_",
                RE::VTABLE::std___Func_impl_no_alloc_std___Binder_std___Unforced_void_UI_detailsPage____void__UI_detailsPage__void_.data(),
                RE::VTABLE::std___Func_impl_no_alloc_std___Binder_std___Unforced_void_UI_detailsPage____void__UI_detailsPage__void_.size(),
                false,
                false,
                0xCCBAC1531E34A065,
                0xCCBAC1531E34A065 },
            { "std___Func_impl_no_alloc_std___Binder_std___Unforced_void_UI_topBar____void__UI_topBar__void_",
                RE::VTABLE::std___Func_impl_no_alloc_std___Binder_std___Unforced_void_UI_topBar____void__UI_topBar__void_.data(),
                RE::VTABLE::std___Func_impl_no_alloc_std___Binder_std___Unforced_void_UI_topBar____void__UI_topBar__void_.size(),
                false,
                false,
                0xF51E004BBC7F2750,
                0xF51E004BBC7F2750 },
            { "std___Func_impl_no_alloc_std___Binder_std___Unforced_void_Warning____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_"
              "std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__Warning_std___Ph_1_const_std___Ph_2_const_std___Ph_3_const__"
              "void_MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___"
              "MarketplaceEvent__MARKETPLACE_REQUEST_RESULT_",
                RE::VTABLE::
                    std___Func_impl_no_alloc_std___Binder_std___Unforced_void_Warning____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__Warning_std___Ph_1_const_std___Ph_2_const_std___Ph_3_const__void_MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT_
                        .data(),
                RE::VTABLE::
                    std___Func_impl_no_alloc_std___Binder_std___Unforced_void_Warning____MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__Warning_std___Ph_1_const_std___Ph_2_const_std___Ph_3_const__void_MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT_
                        .size(),
                false,
                false,
                0xFF8ED42A3DD4C723,
                0xFF8ED42A3DD4C723 },
            { "std___Func_impl_no_alloc_void___BSPlatform__BNetResult_unsigned__int64_BSPlatform__BNetStreamStatus_unsignedchar_unsigned__int64__void_BSPlatform__BNetResult_"
              "unsigned__int64_BSPlatform__BNetStreamStatus_unsignedchar_unsigned__int64_",
                RE::VTABLE::
                    std___Func_impl_no_alloc_void___BSPlatform__BNetResult_unsigned__int64_BSPlatform__BNetStreamStatus_unsignedchar_unsigned__int64__void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BNetStreamStatus_unsignedchar_unsigned__int64_
                        .data(),
                RE::VTABLE::
                    std___Func_impl_no_alloc_void___BSPlatform__BNetResult_unsigned__int64_BSPlatform__BNetStreamStatus_unsignedchar_unsigned__int64__void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BNetStreamStatus_unsignedchar_unsigned__int64_
                        .size(),
                false,
                false,
                0x15C4094080501F74,
                0x15C4094080501F74 },
            { "std___Func_impl_no_alloc_void___BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSUserContentCollectionconst__void_BSPlatform__BNetResult_unsigned__int64_"
              "BSPlatform__BSUserContentCollectionconst_",
                RE::VTABLE::
                    std___Func_impl_no_alloc_void___BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSUserContentCollectionconst__void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSUserContentCollectionconst_
                        .data(),
                RE::VTABLE::
                    std___Func_impl_no_alloc_void___BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSUserContentCollectionconst__void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__BSUserContentCollectionconst_
                        .size(),
                false,
                false,
                0x019F48258826D0A7,
                0x019F48258826D0A7 },
            { "std___Func_impl_no_alloc_void___BSPlatform__BNetResult_unsigned__int64_BSPlatform__Vccs__BundlePreviewInfo__void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__"
              "Vccs__BundlePreviewInfo_",
                RE::VTABLE::
                    std___Func_impl_no_alloc_void___BSPlatform__BNetResult_unsigned__int64_BSPlatform__Vccs__BundlePreviewInfo__void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__Vccs__BundlePreviewInfo_
                        .data(),
                RE::VTABLE::
                    std___Func_impl_no_alloc_void___BSPlatform__BNetResult_unsigned__int64_BSPlatform__Vccs__BundlePreviewInfo__void_BSPlatform__BNetResult_unsigned__int64_BSPlatform__Vccs__BundlePreviewInfo_
                        .size(),
                false,
                false,
                0x09934229504A4201,
                0x09934229504A4201 },
            { "std___Func_impl_no_alloc_void___BSPlatform__BNetResult_unsigned__int64_BSTArray_BSFixedString_BSTArrayHeapAllocator_const__void_BSPlatform__BNetResult_unsigned__"
              "int64_BSTArray_BSFixedString_BSTArrayHeapAllocator_const_",
                RE::VTABLE::
                    std___Func_impl_no_alloc_void___BSPlatform__BNetResult_unsigned__int64_BSTArray_BSFixedString_BSTArrayHeapAllocator_const__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSFixedString_BSTArrayHeapAllocator_const_
                        .data(),
                RE::VTABLE::
                    std___Func_impl_no_alloc_void___BSPlatform__BNetResult_unsigned__int64_BSTArray_BSFixedString_BSTArrayHeapAllocator_const__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSFixedString_BSTArrayHeapAllocator_const_
                        .size(),
                false,
                false,
                0x7F93B9FF6710B3E0,
                0x7F93B9FF6710B3E0 },
            { "std___Func_impl_no_alloc_void___BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContentCollection_BSTArrayHeapAllocator_const__void_BSPlatform__"
              "BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContentCollection_BSTArrayHeapAllocator_const_",
                RE::VTABLE::
                    std___Func_impl_no_alloc_void___BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContentCollection_BSTArrayHeapAllocator_const__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContentCollection_BSTArrayHeapAllocator_const_
                        .data(),
                RE::VTABLE::
                    std___Func_impl_no_alloc_void___BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContentCollection_BSTArrayHeapAllocator_const__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_BSPlatform__BSUserContentCollection_BSTArrayHeapAllocator_const_
                        .size(),
                false,
                false,
                0xA3AD3CF1D752133F,
                0xA3AD3CF1D752133F },
            { "std___Func_impl_no_alloc_void___BSPlatform__BNetResult_unsigned__int64_BSTArray_unsignedint_BSTArrayHeapAllocator_const__void_BSPlatform__BNetResult_unsigned__"
              "int64_BSTArray_unsignedint_BSTArrayHeapAllocator_const_",
                RE::VTABLE::
                    std___Func_impl_no_alloc_void___BSPlatform__BNetResult_unsigned__int64_BSTArray_unsignedint_BSTArrayHeapAllocator_const__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_unsignedint_BSTArrayHeapAllocator_const_
                        .data(),
                RE::VTABLE::
                    std___Func_impl_no_alloc_void___BSPlatform__BNetResult_unsigned__int64_BSTArray_unsignedint_BSTArrayHeapAllocator_const__void_BSPlatform__BNetResult_unsigned__int64_BSTArray_unsignedint_BSTArrayHeapAllocator_const_
                        .size(),
                false,
                false,
                0xD119A4CB3905CE91,
                0xD119A4CB3905CE91 },
            { "std___Func_impl_no_alloc_void___BSPlatform__BNetResult_unsigned__int64_charconst_charconst__void_BSPlatform__BNetResult_unsigned__int64_charconst_charconst_",
                RE::VTABLE::
                    std___Func_impl_no_alloc_void___BSPlatform__BNetResult_unsigned__int64_charconst_charconst__void_BSPlatform__BNetResult_unsigned__int64_charconst_charconst_
                        .data(),
                RE::VTABLE::
                    std___Func_impl_no_alloc_void___BSPlatform__BNetResult_unsigned__int64_charconst_charconst__void_BSPlatform__BNetResult_unsigned__int64_charconst_charconst_
                        .size(),
                false,
                false,
                0x1CD485B6DED8F1D2,
                0x1CD485B6DED8F1D2 },
            { "std___Func_impl_no_alloc_void___BSPlatform__BNetResult_unsigned__int64_charconst_std__vector_BSPlatform__BSEntitlementMapping_std__allocator_BSPlatform__"
              "BSEntitlementMapping____void_BSPlatform__BNetResult_unsigned__int64_charconst_std__vector_BSPlatform__BSEntitlementMapping_std__allocator_BSPlatform__"
              "BSEntitlementMapping___",
                RE::VTABLE::
                    std___Func_impl_no_alloc_void___BSPlatform__BNetResult_unsigned__int64_charconst_std__vector_BSPlatform__BSEntitlementMapping_std__allocator_BSPlatform__BSEntitlementMapping____void_BSPlatform__BNetResult_unsigned__int64_charconst_std__vector_BSPlatform__BSEntitlementMapping_std__allocator_BSPlatform__BSEntitlementMapping___
                        .data(),
                RE::VTABLE::
                    std___Func_impl_no_alloc_void___BSPlatform__BNetResult_unsigned__int64_charconst_std__vector_BSPlatform__BSEntitlementMapping_std__allocator_BSPlatform__BSEntitlementMapping____void_BSPlatform__BNetResult_unsigned__int64_charconst_std__vector_BSPlatform__BSEntitlementMapping_std__allocator_BSPlatform__BSEntitlementMapping___
                        .size(),
                false,
                false,
                0xE493877E83C93B1C,
                0xE493877E83C93B1C },
            { "std___Func_impl_no_alloc_void___BSPlatform__BNetResult_unsigned__int64_std__shared_ptr_void__unsigned__int64__void_BSPlatform__BNetResult_unsigned__int64_std__"
              "shared_ptr_void__unsigned__int64_",
                RE::VTABLE::
                    std___Func_impl_no_alloc_void___BSPlatform__BNetResult_unsigned__int64_std__shared_ptr_void__unsigned__int64__void_BSPlatform__BNetResult_unsigned__int64_std__shared_ptr_void__unsigned__int64_
                        .data(),
                RE::VTABLE::
                    std___Func_impl_no_alloc_void___BSPlatform__BNetResult_unsigned__int64_std__shared_ptr_void__unsigned__int64__void_BSPlatform__BNetResult_unsigned__int64_std__shared_ptr_void__unsigned__int64_
                        .size(),
                false,
                false,
                0x7E9A8D6BB09446A1,
                0x7E9A8D6BB09446A1 },
            { "std___Func_impl_no_alloc_void___BSTArray_BSPlatform__BSContentId_BSTArrayHeapAllocator_const__void_BSTArray_BSPlatform__BSContentId_BSTArrayHeapAllocator_const_",
                RE::VTABLE::
                    std___Func_impl_no_alloc_void___BSTArray_BSPlatform__BSContentId_BSTArrayHeapAllocator_const__void_BSTArray_BSPlatform__BSContentId_BSTArrayHeapAllocator_const_
                        .data(),
                RE::VTABLE::
                    std___Func_impl_no_alloc_void___BSTArray_BSPlatform__BSContentId_BSTArrayHeapAllocator_const__void_BSTArray_BSPlatform__BSContentId_BSTArrayHeapAllocator_const_
                        .size(),
                false,
                false,
                0x92FFBD453279E1FA,
                0x92FFBD453279E1FA },
            { "std___Func_impl_no_alloc_void___DownloadAll__DownloadAllResult_BSPlatform__BNetResult_unsignedint__void_DownloadAll__DownloadAllResult_BSPlatform__BNetResult_"
              "unsignedint_",
                RE::VTABLE::
                    std___Func_impl_no_alloc_void___DownloadAll__DownloadAllResult_BSPlatform__BNetResult_unsignedint__void_DownloadAll__DownloadAllResult_BSPlatform__BNetResult_unsignedint_
                        .data(),
                RE::VTABLE::
                    std___Func_impl_no_alloc_void___DownloadAll__DownloadAllResult_BSPlatform__BNetResult_unsignedint__void_DownloadAll__DownloadAllResult_BSPlatform__BNetResult_unsignedint_
                        .size(),
                false,
                false,
                0x991F81E4D13CEA95,
                0x991F81E4D13CEA95 },
            { "std___Func_impl_no_alloc_void___MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__"
              "MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__void_MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__"
              "MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT_",
                RE::VTABLE::
                    std___Func_impl_no_alloc_void___MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__void_MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT_
                        .data(),
                RE::VTABLE::
                    std___Func_impl_no_alloc_void___MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT__void_MarketplaceEvent__MARKETPLACE_EVENT_TYPE_std__vector_MarketplaceEvent__MarketplaceEventDetail_std__allocator_MarketplaceEvent__MarketplaceEventDetail___MarketplaceEvent__MARKETPLACE_REQUEST_RESULT_
                        .size(),
                false,
                false,
                0xBF28732C398CD722,
                0xBF28732C398CD722 },
            { "std___Func_impl_no_alloc_void___Upsell__UpsellResult_bool__void_Upsell__UpsellResult_bool_",
                RE::VTABLE::std___Func_impl_no_alloc_void___Upsell__UpsellResult_bool__void_Upsell__UpsellResult_bool_.data(),
                RE::VTABLE::std___Func_impl_no_alloc_void___Upsell__UpsellResult_bool__void_Upsell__UpsellResult_bool_.size(),
                false,
                false,
                0x029E36889AF214B6,
                0x029E36889AF214B6 },
            { "std___Func_impl_no_alloc_void___charconst_bool__void_charconst_bool_",
                RE::VTABLE::std___Func_impl_no_alloc_void___charconst_bool__void_charconst_bool_.data(),
                RE::VTABLE::std___Func_impl_no_alloc_void___charconst_bool__void_charconst_bool_.size(),
                false,
                false,
                0x352101D729CCC322,
                0x352101D729CCC322 },
            { "std___Func_impl_no_alloc_void___cpr__CurlHolder__void_cpr__CurlHolder_",
                RE::VTABLE::std___Func_impl_no_alloc_void___cpr__CurlHolder__void_cpr__CurlHolder_.data(),
                RE::VTABLE::std___Func_impl_no_alloc_void___cpr__CurlHolder__void_cpr__CurlHolder_.size(),
                false,
                false,
                0x043EED3AFF371930,
                0x043EED3AFF371930 },
            { "std___LaunchPad_std__unique_ptr_std__tuple__lambda_1ee3660224f477add4b6d3886ad28d9c__charconst__std__default_delete_std__tuple__lambda_"
              "1ee3660224f477add4b6d3886ad28d9c__charconst____",
                RE::VTABLE::
                    std___LaunchPad_std__unique_ptr_std__tuple__lambda_1ee3660224f477add4b6d3886ad28d9c__charconst__std__default_delete_std__tuple__lambda_1ee3660224f477add4b6d3886ad28d9c__charconst____
                        .data(),
                RE::VTABLE::
                    std___LaunchPad_std__unique_ptr_std__tuple__lambda_1ee3660224f477add4b6d3886ad28d9c__charconst__std__default_delete_std__tuple__lambda_1ee3660224f477add4b6d3886ad28d9c__charconst____
                        .size(),
                false,
                false,
                0xBF5C001CD8F3AA23,
                0xBF5C001CD8F3AA23 },
            { "std___Ref_count_BSPlatform__BSReleaseNote_",
                RE::VTABLE::std___Ref_count_BSPlatform__BSReleaseNote_.data(),
                RE::VTABLE::std___Ref_count_BSPlatform__BSReleaseNote_.size(),
                false,
                false,
                0x6803F521AF85C863,
                0x6803F521AF85C863 },
            { "std___Ref_count_obj_BNETRequester__BundlePreviewRequestResponse_",
                RE::VTABLE::std___Ref_count_obj_BNETRequester__BundlePreviewRequestResponse_.data(),
                RE::VTABLE::std___Ref_count_obj_BNETRequester__BundlePreviewRequestResponse_.size(),
                false,
                false,
                0x453B4FFB22738C93,
                0x453B4FFB22738C93 },
            { "std___Ref_count_obj_BNETRequester__CollectionListRequestResponse_",
                RE::VTABLE::std___Ref_count_obj_BNETRequester__CollectionListRequestResponse_.data(),
                RE::VTABLE::std___Ref_count_obj_BNETRequester__CollectionListRequestResponse_.size(),
                false,
                false,
                0xD390E0BFF358DF89,
                0xD390E0BFF358DF89 },
            { "std___Ref_count_obj_BNETRequester__CollectionRequestResponse_",
                RE::VTABLE::std___Ref_count_obj_BNETRequester__CollectionRequestResponse_.data(),
                RE::VTABLE::std___Ref_count_obj_BNETRequester__CollectionRequestResponse_.size(),
                false,
                false,
                0xE23E1B964486EC35,
                0xE23E1B964486EC35 },
            { "std___Ref_count_obj_BNETRequester__CreationListRequestResponse_",
                RE::VTABLE::std___Ref_count_obj_BNETRequester__CreationListRequestResponse_.data(),
                RE::VTABLE::std___Ref_count_obj_BNETRequester__CreationListRequestResponse_.size(),
                false,
                false,
                0x72CE699238F3E6BA,
                0x72CE699238F3E6BA },
            { "std___Ref_count_obj_BNETRequester__CreationRequestResponse_",
                RE::VTABLE::std___Ref_count_obj_BNETRequester__CreationRequestResponse_.data(),
                RE::VTABLE::std___Ref_count_obj_BNETRequester__CreationRequestResponse_.size(),
                false,
                false,
                0x59DBE903AE581DD2,
                0x59DBE903AE581DD2 },
            { "std___Ref_count_obj_BNETRequester__ImageRequestResponse_",
                RE::VTABLE::std___Ref_count_obj_BNETRequester__ImageRequestResponse_.data(),
                RE::VTABLE::std___Ref_count_obj_BNETRequester__ImageRequestResponse_.size(),
                false,
                false,
                0x06D3205EDBF457D8,
                0x06D3205EDBF457D8 },
            { "std___Ref_count_obj_BNETRequester__IntRequestResponse_",
                RE::VTABLE::std___Ref_count_obj_BNETRequester__IntRequestResponse_.data(),
                RE::VTABLE::std___Ref_count_obj_BNETRequester__IntRequestResponse_.size(),
                false,
                false,
                0x64C399FE5D3A141C,
                0x64C399FE5D3A141C },
            { "std___Ref_count_obj_BNETRequester__LegalDocumentListRequestResponse_",
                RE::VTABLE::std___Ref_count_obj_BNETRequester__LegalDocumentListRequestResponse_.data(),
                RE::VTABLE::std___Ref_count_obj_BNETRequester__LegalDocumentListRequestResponse_.size(),
                false,
                false,
                0x3BA7C9F497BC624B,
                0x3BA7C9F497BC624B },
            { "std___Ref_count_obj_BNETRequester__ModListRequestResponse_",
                RE::VTABLE::std___Ref_count_obj_BNETRequester__ModListRequestResponse_.data(),
                RE::VTABLE::std___Ref_count_obj_BNETRequester__ModListRequestResponse_.size(),
                false,
                false,
                0x80D30A401E1AFA1F,
                0x80D30A401E1AFA1F },
            { "std___Ref_count_obj_BNETRequester__ModRequestResponse_",
                RE::VTABLE::std___Ref_count_obj_BNETRequester__ModRequestResponse_.data(),
                RE::VTABLE::std___Ref_count_obj_BNETRequester__ModRequestResponse_.size(),
                false,
                false,
                0x52D45E782D8B2C37,
                0x52D45E782D8B2C37 },
            { "std___Ref_count_obj_BNETRequester__RequestResponse_",
                RE::VTABLE::std___Ref_count_obj_BNETRequester__RequestResponse_.data(),
                RE::VTABLE::std___Ref_count_obj_BNETRequester__RequestResponse_.size(),
                false,
                false,
                0xF5BBF8010D259359,
                0xF5BBF8010D259359 },
            { "std___Ref_count_obj_BNETRequester__StreamRequestResponse_",
                RE::VTABLE::std___Ref_count_obj_BNETRequester__StreamRequestResponse_.data(),
                RE::VTABLE::std___Ref_count_obj_BNETRequester__StreamRequestResponse_.size(),
                false,
                false,
                0x85050B61CD636DC1,
                0x85050B61CD636DC1 },
            { "std___Ref_count_obj_BNETRequester__StringListRequestResponse_",
                RE::VTABLE::std___Ref_count_obj_BNETRequester__StringListRequestResponse_.data(),
                RE::VTABLE::std___Ref_count_obj_BNETRequester__StringListRequestResponse_.size(),
                false,
                false,
                0x5C48098B1FEAE21E,
                0x5C48098B1FEAE21E },
            { "std___Ref_count_obj_BNETRequester__StringRequestResponse_",
                RE::VTABLE::std___Ref_count_obj_BNETRequester__StringRequestResponse_.data(),
                RE::VTABLE::std___Ref_count_obj_BNETRequester__StringRequestResponse_.size(),
                false,
                false,
                0x95FB1E1B6A8E9F96,
                0x95FB1E1B6A8E9F96 },
            { "std___Ref_count_obj_BNETRequester__StringStringRequestResponse_",
                RE::VTABLE::std___Ref_count_obj_BNETRequester__StringStringRequestResponse_.data(),
                RE::VTABLE::std___Ref_count_obj_BNETRequester__StringStringRequestResponse_.size(),
                false,
                false,
                0xFBA7ABFAF8B17F7D,
                0xFBA7ABFAF8B17F7D },
            { "std___Ref_count_obj_BNETRequester__UInt32ListRequestResponse_",
                RE::VTABLE::std___Ref_count_obj_BNETRequester__UInt32ListRequestResponse_.data(),
                RE::VTABLE::std___Ref_count_obj_BNETRequester__UInt32ListRequestResponse_.size(),
                false,
                false,
                0xC40E263E3D0F74AA,
                0xC40E263E3D0F74AA },
            { "std___Ref_count_obj_BSPlatform__BSMarketplaceImage_",
                RE::VTABLE::std___Ref_count_obj_BSPlatform__BSMarketplaceImage_.data(),
                RE::VTABLE::std___Ref_count_obj_BSPlatform__BSMarketplaceImage_.size(),
                false,
                false,
                0xC7E2E0164DB03008,
                0xC7E2E0164DB03008 },
            { "std___Ref_count_obj_BSPlatform__contentFetchHandler_",
                RE::VTABLE::std___Ref_count_obj_BSPlatform__contentFetchHandler_.data(),
                RE::VTABLE::std___Ref_count_obj_BSPlatform__contentFetchHandler_.size(),
                false,
                false,
                0x596E470BD2AF4492,
                0x596E470BD2AF4492 },
            { "std___Ref_count_obj_BSPlatform__pagedAuthorContentSearch_",
                RE::VTABLE::std___Ref_count_obj_BSPlatform__pagedAuthorContentSearch_.data(),
                RE::VTABLE::std___Ref_count_obj_BSPlatform__pagedAuthorContentSearch_.size(),
                false,
                false,
                0x576645005E120A5F,
                0x576645005E120A5F },
            { "std___Ref_count_obj_BSPlatform__pagedContentSearch_",
                RE::VTABLE::std___Ref_count_obj_BSPlatform__pagedContentSearch_.data(),
                RE::VTABLE::std___Ref_count_obj_BSPlatform__pagedContentSearch_.size(),
                false,
                false,
                0x9FF8475FD28D46EC,
                0x9FF8475FD28D46EC },
            { "std___Ref_count_obj_BSPlatform__pagedPlayerContentSearchBundles_",
                RE::VTABLE::std___Ref_count_obj_BSPlatform__pagedPlayerContentSearchBundles_.data(),
                RE::VTABLE::std___Ref_count_obj_BSPlatform__pagedPlayerContentSearchBundles_.size(),
                false,
                false,
                0xA027A63619397606,
                0xA027A63619397606 },
            { "std___Ref_count_obj_BSPlatform__pagedPlayerContentSearch_",
                RE::VTABLE::std___Ref_count_obj_BSPlatform__pagedPlayerContentSearch_.data(),
                RE::VTABLE::std___Ref_count_obj_BSPlatform__pagedPlayerContentSearch_.size(),
                false,
                false,
                0x5BF0C2A205043C69,
                0x5BF0C2A205043C69 },
            { "std___Ref_count_obj_BSPlatform__searchResultHandler_",
                RE::VTABLE::std___Ref_count_obj_BSPlatform__searchResultHandler_.data(),
                RE::VTABLE::std___Ref_count_obj_BSPlatform__searchResultHandler_.size(),
                false,
                false,
                0x0ED03C6853FEAA54,
                0x0ED03C6853FEAA54 },
            { "std___Ref_count_obj_MarketplaceEvent__make_EventHandlerEnabler_",
                RE::VTABLE::std___Ref_count_obj_MarketplaceEvent__make_EventHandlerEnabler_.data(),
                RE::VTABLE::std___Ref_count_obj_MarketplaceEvent__make_EventHandlerEnabler_.size(),
                false,
                false,
                0x0D2440684F69BEE9,
                0x0D2440684F69BEE9 },
            { "std___Ref_count_obj_cpr__Session_",
                RE::VTABLE::std___Ref_count_obj_cpr__Session_.data(),
                RE::VTABLE::std___Ref_count_obj_cpr__Session_.size(),
                false,
                false,
                0x83B290FA68D1DECA,
                0x83B290FA68D1DECA },
            { "std___Ref_count_obj_nlohmann__detail__input_buffer_adapter_",
                RE::VTABLE::std___Ref_count_obj_nlohmann__detail__input_buffer_adapter_.data(),
                RE::VTABLE::std___Ref_count_obj_nlohmann__detail__input_buffer_adapter_.size(),
                false,
                false,
                0x5014781E048DA7D2,
                0x5014781E048DA7D2 },
            { "std___Ref_count_obj_nlohmann__detail__output_string_adapter_char_std__basic_string_char_std__char_traits_char__std__allocator_char____",
                RE::VTABLE::std___Ref_count_obj_nlohmann__detail__output_string_adapter_char_std__basic_string_char_std__char_traits_char__std__allocator_char____.data(),
                RE::VTABLE::std___Ref_count_obj_nlohmann__detail__output_string_adapter_char_std__basic_string_char_std__char_traits_char__std__allocator_char____.size(),
                false,
                false,
                0x4EAE5185BB8F7C44,
                0x4EAE5185BB8F7C44 },
            { "std___Ref_count_obj_std__basic_string_char_std__char_traits_char__std__allocator_char__const_",
                RE::VTABLE::std___Ref_count_obj_std__basic_string_char_std__char_traits_char__std__allocator_char__const_.data(),
                RE::VTABLE::std___Ref_count_obj_std__basic_string_char_std__char_traits_char__std__allocator_char__const_.size(),
                false,
                false,
                0xDF5C39CEE8DADA65,
                0xDF5C39CEE8DADA65 },
            { "std___Ref_count_resource_unsignedchar__lambda_d87e5165e8580a06382cfba18d28ca5f__",
                RE::VTABLE::std___Ref_count_resource_unsignedchar__lambda_d87e5165e8580a06382cfba18d28ca5f__.data(),
                RE::VTABLE::std___Ref_count_resource_unsignedchar__lambda_d87e5165e8580a06382cfba18d28ca5f__.size(),
                false,
                false,
                0x993FFD6027A3E320,
                0x993FFD6027A3E320 },
            { "std___Ref_count_resource_unsignedchar__lambda_dc2c6e289b47090a5dc26099a3758499__",
                RE::VTABLE::std___Ref_count_resource_unsignedchar__lambda_dc2c6e289b47090a5dc26099a3758499__.data(),
                RE::VTABLE::std___Ref_count_resource_unsignedchar__lambda_dc2c6e289b47090a5dc26099a3758499__.size(),
                false,
                false,
                0x5FD9342A9026E1A8,
                0x5FD9342A9026E1A8 },
            { "std__basic_ifstream_char_std__char_traits_char__",
                RE::VTABLE::std__basic_ifstream_char_std__char_traits_char__.data(),
                RE::VTABLE::std__basic_ifstream_char_std__char_traits_char__.size(),
                false,
                false,
                0xA27039F68C81B4C2,
                0xA27039F68C81B4C2 },
            { "std__basic_istringstream_char_std__char_traits_char__std__allocator_char__",
                RE::VTABLE::std__basic_istringstream_char_std__char_traits_char__std__allocator_char__.data(),
                RE::VTABLE::std__basic_istringstream_char_std__char_traits_char__std__allocator_char__.size(),
                false,
                false,
                0xED558B9E3823A609,
                0xED558B9E3823A609 },
            { "std__overflow_error", RE::VTABLE::std__overflow_error.data(), RE::VTABLE::std__overflow_error.size(), false, false, 0xC852DB5DF9C11EFF, 0xC852DB5DF9C11EFF },
            { "std__runtime_error", RE::VTABLE::std__runtime_error.data(), RE::VTABLE::std__runtime_error.size(), false, false, 0x6CFE7D893B7C473F, 0x6CFE7D893B7C473F },
            { "std__underflow_error", RE::VTABLE::std__underflow_error.data(), RE::VTABLE::std__underflow_error.size(), false, false, 0x5DEBC231890D8391, 0x5DEBC231890D8391 },
            { "stl____DefaultThreadPool",
                RE::VTABLE::stl____DefaultThreadPool.data(),
                RE::VTABLE::stl____DefaultThreadPool.size(),
                false,
                false,
                0xE2B52FF5A66768BD,
                0xE2B52FF5A66768BD },
            { "stl__unique_function_impl__detail__TypeErasedFuncImpl__lambda_45ef84931dabffb562e06d7529060cdf__void_",
                RE::VTABLE::stl__unique_function_impl__detail__TypeErasedFuncImpl__lambda_45ef84931dabffb562e06d7529060cdf__void_.data(),
                RE::VTABLE::stl__unique_function_impl__detail__TypeErasedFuncImpl__lambda_45ef84931dabffb562e06d7529060cdf__void_.size(),
                false,
                false,
                0x77F3EEEEFE4B2B07,
                0x77F3EEEEFE4B2B07 },
            { "stl__unique_function_impl__detail__TypeErasedFuncImpl__lambda_4cca4093247e06a30d9245b32ecdcef4__void_",
                RE::VTABLE::stl__unique_function_impl__detail__TypeErasedFuncImpl__lambda_4cca4093247e06a30d9245b32ecdcef4__void_.data(),
                RE::VTABLE::stl__unique_function_impl__detail__TypeErasedFuncImpl__lambda_4cca4093247e06a30d9245b32ecdcef4__void_.size(),
                false,
                false,
                0x90049DC94CC30701,
                0x90049DC94CC30701 },
            { "stl__unique_function_impl__detail__TypeErasedFuncImpl__lambda_60302739546501aa02ae2bfdd4df4525__void_",
                RE::VTABLE::stl__unique_function_impl__detail__TypeErasedFuncImpl__lambda_60302739546501aa02ae2bfdd4df4525__void_.data(),
                RE::VTABLE::stl__unique_function_impl__detail__TypeErasedFuncImpl__lambda_60302739546501aa02ae2bfdd4df4525__void_.size(),
                false,
                false,
                0x0F9EB1B2BC610394,
                0x0F9EB1B2BC610394 },
            { "stl__unique_function_impl__detail__TypeErasedFuncImpl__lambda_6424b75f6baa5ca59bd0c2549ac3db5f__void_",
                RE::VTABLE::stl__unique_function_impl__detail__TypeErasedFuncImpl__lambda_6424b75f6baa5ca59bd0c2549ac3db5f__void_.data(),
                RE::VTABLE::stl__unique_function_impl__detail__TypeErasedFuncImpl__lambda_6424b75f6baa5ca59bd0c2549ac3db5f__void_.size(),
                false,
                false,
                0x2B0028ECA4CC776D,
                0x2B0028ECA4CC776D },
            { "stl__unique_function_impl__detail__TypeErasedFuncImpl__lambda_bb23c76ad607435c45434a5678a260c3__bool_",
                RE::VTABLE::stl__unique_function_impl__detail__TypeErasedFuncImpl__lambda_bb23c76ad607435c45434a5678a260c3__bool_.data(),
                RE::VTABLE::stl__unique_function_impl__detail__TypeErasedFuncImpl__lambda_bb23c76ad607435c45434a5678a260c3__bool_.size(),
                false,
                false,
                0x911AE71B466723C8,
                0x911AE71B466723C8 },
            { "stl__unique_function_impl__detail__TypeErasedFuncImpl__lambda_c7f4e832f5036fb4a2250ca3b5ee2522__void_",
                RE::VTABLE::stl__unique_function_impl__detail__TypeErasedFuncImpl__lambda_c7f4e832f5036fb4a2250ca3b5ee2522__void_.data(),
                RE::VTABLE::stl__unique_function_impl__detail__TypeErasedFuncImpl__lambda_c7f4e832f5036fb4a2250ca3b5ee2522__void_.size(),
                false,
                false,
                0x351550767010BB96,
                0x351550767010BB96 },
            { "stl__unique_function_impl__detail__TypeErasedFuncImpl__lambda_d98f73bf2d8fe256dab53061350bc935__void_",
                RE::VTABLE::stl__unique_function_impl__detail__TypeErasedFuncImpl__lambda_d98f73bf2d8fe256dab53061350bc935__void_.data(),
                RE::VTABLE::stl__unique_function_impl__detail__TypeErasedFuncImpl__lambda_d98f73bf2d8fe256dab53061350bc935__void_.size(),
                false,
                false,
                0x7CDAF746C59E4F64,
                0x7CDAF746C59E4F64 },
            { "stl__unique_function_impl__detail__TypeErasedFuncImpl__lambda_e05b5d316d57cfd08877bb4e1aa8db9e__void_",
                RE::VTABLE::stl__unique_function_impl__detail__TypeErasedFuncImpl__lambda_e05b5d316d57cfd08877bb4e1aa8db9e__void_.data(),
                RE::VTABLE::stl__unique_function_impl__detail__TypeErasedFuncImpl__lambda_e05b5d316d57cfd08877bb4e1aa8db9e__void_.size(),
                false,
                false,
                0xB86484D59A8C9189,
                0xB86484D59A8C9189 },
            { "stl__unique_function_impl__detail__TypeErasedFuncImpl__lambda_eaea43411fd02408ba255dd4ade0107a__bool_",
                RE::VTABLE::stl__unique_function_impl__detail__TypeErasedFuncImpl__lambda_eaea43411fd02408ba255dd4ade0107a__bool_.data(),
                RE::VTABLE::stl__unique_function_impl__detail__TypeErasedFuncImpl__lambda_eaea43411fd02408ba255dd4ade0107a__bool_.size(),
                false,
                false,
                0xC258DA63A226E647,
                0xC258DA63A226E647 },
            { "stl__unique_function_impl__detail__TypeErasedFuncImpl__lambda_fad81f0f8f3e1bbc4511e296982f7793__void_",
                RE::VTABLE::stl__unique_function_impl__detail__TypeErasedFuncImpl__lambda_fad81f0f8f3e1bbc4511e296982f7793__void_.data(),
                RE::VTABLE::stl__unique_function_impl__detail__TypeErasedFuncImpl__lambda_fad81f0f8f3e1bbc4511e296982f7793__void_.size(),
                false,
                false,
                0x309F140941AAD113,
                0x309F140941AAD113 },
            { "stl__unique_function_impl__detail__TypeErasedFuncImpl_stl__optional_ClientBIMetrics__HeartBeat__Metrics____void__stl__optional_ClientBIMetrics__HeartBeat__Metrics_"
              "_",
                RE::VTABLE::
                    stl__unique_function_impl__detail__TypeErasedFuncImpl_stl__optional_ClientBIMetrics__HeartBeat__Metrics____void__stl__optional_ClientBIMetrics__HeartBeat__Metrics__
                        .data(),
                RE::VTABLE::
                    stl__unique_function_impl__detail__TypeErasedFuncImpl_stl__optional_ClientBIMetrics__HeartBeat__Metrics____void__stl__optional_ClientBIMetrics__HeartBeat__Metrics__
                        .size(),
                false,
                false,
                0x5E929D29189857A8,
                0x5E929D29189857A8 },
        };

    /**
     * FNV-1a of a decorated name, leaving out the hex of each anonymous namespace ("?A0x1a2b3c4d@"), which differs
     * from build to build.
     */
    std::uint64_t nameHash(const std::string_view decorated)
    {
        std::uint64_t hash = 0xCBF29CE484222325;
        const auto feed = [&](const char c) {
            hash = (hash ^ static_cast<unsigned char>(c)) * 0x100000001B3;
        };
        for (std::size_t i = 0; i < decorated.size();) {
            if (decorated.substr(i, 4) == "?A0x") {
                for (const char c : std::string_view{ "?A0x" }) {
                    feed(c);
                }
                i += 4;
                while (i < decorated.size() && std::isxdigit(static_cast<unsigned char>(decorated[i]))) {
                    ++i;
                }
                continue;
            }
            feed(decorated[i++]);
        }
        return hash;
    }

    /**
     * The decorated name in the type descriptor at `address`, read guarded; nullopt when it isn't one.
     */
    std::optional<std::string> typeDescriptorName(const std::uintptr_t address)
    {
        std::string name;
        for (std::size_t i = 0; i < MAX_NAME; ++i) {
            const auto c = REL::guarded_read<char>(address + TYPE_DESCRIPTOR_NAME_OFFSET + i);
            if (!c) {
                return std::nullopt;
            }
            if (*c == '\0') {
                break;
            }
            name += *c;
        }
        return name.starts_with('.') ? std::optional{ name } : std::nullopt;
    }

    /**
     * The offset of the base class a vtable is for, from the vtable's complete object locator.
     */
    std::optional<std::uint32_t> baseOffset(const std::uintptr_t vtable)
    {
        const auto locator = REL::guarded_read<std::uintptr_t>(vtable - sizeof(std::uintptr_t));
        const auto col = locator ? REL::guarded_read<RE::RTTI::CompleteObjectLocator>(*locator) : std::nullopt;
        return col ? std::optional{ col->offset } : std::nullopt;
    }

    struct Progress
    {
        std::size_t next = 0;
        int checked = 0;
        int withoutId = 0;
        int withoutVrId = 0;
        std::string problem;
    };

    /**
     * Checks one entry: each nonzero ID is a type descriptor (RTTI) or a vtable whose locator names the class
     * (vtable), the name's hash is the expected one, and a vtable array's bases rise from 0. An ID of 0 is
     * counted, not resolved: resolving it stops the plugin. So is an entry whose ID VR's Address Library lacks.
     */
    void checkEntry(const Entry& entry, Progress& progress)
    {
        if (REL::Module::IsVR() && entry.noVrId) {
            ++progress.withoutVrId;
            return;
        }
        const auto expected = REL::Module::GetRuntime() == REL::Module::Runtime::NG ? entry.expected984 : entry.expected;
        std::int64_t last = -1;
        for (std::size_t i = 0; i < entry.count && progress.problem.empty(); ++i) {
            const auto id = entry.ids.number(i);
            if (id == 0) {
                ++progress.withoutId;
                continue;
            }
            const std::uintptr_t address = entry.ids.address(i);
            std::optional<std::string> name;
            if (entry.rtti) {
                name = typeDescriptorName(address);
            } else if (const auto rtti = re_bench::re::rttiName(&address)) {
                name = rtti->decorated;
            }
            if (!name) {
                progress.problem = std::format("{}[{}]: ID {} is no {}", entry.name, i, id, entry.rtti ? "type descriptor" : "vtable");
            } else if (nameHash(*name) != expected) {
                progress.problem = std::format("{}[{}]: ID {} is {}", entry.name, i, id, *name);
            } else if (!entry.rtti) {
                // a one-vtable class may keep it in a virtual base, off 0 (std::basic_ifstream at 0xB0)
                const auto offset = baseOffset(address);
                if (!offset || *offset <= last || (i == 0 && *offset != 0 && entry.count > 1)) {
                    progress.problem = std::format("{}[{}]: ID {} is for the base at {:#x}, after {:#x}", entry.name, i, id, offset.value_or(~0u), last);
                } else {
                    last = *offset;
                }
            }
            if (progress.problem.empty()) {
                ++progress.checked;
            }
        }
    }

    Step checkTables(Context& ctx)
    {
        auto& progress = ctx.state<Progress>();
        const std::size_t total = std::size(ENTRIES);
        const std::size_t end = std::min(total, progress.next + ENTRIES_PER_STEP);
        for (; progress.next < end && progress.problem.empty(); ++progress.next) {
            checkEntry(ENTRIES[progress.next], progress);
        }
        if (!progress.problem.empty()) {
            ctx.note("checked", std::to_string(progress.checked));
            return Step::fail(progress.problem);
        }
        if (progress.next < total) {
            return Step::next();
        }
        ctx.note("entries", std::to_string(total));
        ctx.note("IDs checked", std::to_string(progress.checked));
        ctx.note("no ID on this runtime", std::to_string(progress.withoutId));
        ctx.note("not in VR's Address Library", std::to_string(progress.withoutVrId));
        return Step::pass(std::format("{} IDs name their class by RTTI; {} are 0 here, {} entries lack a VR ID", progress.checked, progress.withoutId, progress.withoutVrId));
    }
}

namespace re_bench::probe
{
    // the running game's RTTI names the class (or type) at each 1.11.x-only RTTI and vtable ID S18 added
    REBENCH_PROBE("S18", "rtti-vtable-ids", Safety::Safe,
        {
            .kind = Kind::Read,
            .frameBudget = 60,
            .description = "Every RTTI and vtable entry S18 added: each ID of this runtime is its type descriptor or its class's vtable by RTTI, bases in order",
        },
        [](Context& ctx) -> Step {
            return checkTables(ctx);
        });
}
