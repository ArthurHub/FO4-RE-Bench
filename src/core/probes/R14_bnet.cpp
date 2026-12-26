// Round 14 (R14), area bnet: the Bethesda.net / Creations client, the mod manager and the telemetry classes.
// bnet-table-ids reads every RTTI and VTABLE entry the area writes, fixes or declares through the running game's own RTTI
// (the lists are generated from the exes); bnet-platform-objects checks the game's own platform
// objects: BSBethesdaPlatform's singleton on every runtime, and on 1.11.240 the uploader and content operations it owns
// and the platform services client.
#include <array>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <string_view>

#include "REL/Guarded.h"
#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

namespace re_bench::probe::r14_bnet
{
    namespace
    {
        // MSVC's TypeDescriptor: the type_info vtable pointer, a spare pointer, then the decorated name
        constexpr std::uintptr_t TYPE_DESCRIPTOR_NAME_OFFSET = 0x10;

        /**
         * The offset of the base class a vtable is for, from the vtable's complete object locator.
         */
        std::optional<std::uint32_t> baseOffset(const std::uintptr_t a_vtable)
        {
            const auto locator = REL::guarded_read<std::uintptr_t>(a_vtable - sizeof(std::uintptr_t));
            const auto col = locator ? REL::guarded_read<RE::RTTI::CompleteObjectLocator>(*locator) : std::nullopt;
            return col ? std::optional{ col->offset } : std::nullopt;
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
         * The address an entry gives on this runtime, 0 where it has none: a RelocationID's 0 is not resolved (its
         * address() stops the plugin on flat), a VariantID resolves its 0 to 0 itself.
         */
        std::uintptr_t resolve(const REL::RelocationID& a_id)
        {
            return a_id.id() ? a_id.address() : 0;
        }

        std::uintptr_t resolve(const REL::VariantID& a_id)
        {
            return a_id.address();
        }

        std::uintptr_t resolve(const REL::ID& a_id)
        {
            return a_id.address();
        }

        /**
         * Counts the entries that are their class's by the game's RTTI and those this runtime has no ID for, and keeps
         * the first problem.
         */
        struct Checked
        {
            int vtables = 0;
            int rttis = 0;
            int withoutId = 0;
            std::string problem;

            /**
             * Each ID of one VTABLE entry is a vtable of the class `a_decorated` names, the first for the part at 0, the
             * others in order of their offset.
             */
            template <class T, std::size_t N>
            void entry(const std::string_view a_decorated, const std::array<T, N>& a_ids)
            {
                std::int64_t last = -1;
                for (std::size_t i = 0; i < N && problem.empty(); ++i) {
                    const std::uintptr_t vtable = resolve(a_ids[i]);
                    if (vtable == 0) {
                        ++withoutId;
                        continue;
                    }
                    const auto name = re::rttiName(&vtable);
                    const auto offset = baseOffset(vtable);
                    if (!name || !offset) {
                        problem = std::format("{}[{}]: {:#x} is no vtable", a_decorated, i, vtable);
                    } else if (name->decorated != a_decorated) {
                        problem = std::format("{}[{}]: {:#x} is the vtable of {}", a_decorated, i, vtable, name->decorated);
                    } else if (static_cast<std::int64_t>(*offset) <= last || (i == 0 && *offset != 0)) {
                        problem = std::format("{}[{}]: the vtable is for the base at {:#x}, after {:#x}", a_decorated, i, *offset, last);
                    } else {
                        last = *offset;
                        ++vtables;
                    }
                }
            }

            /**
             * An RTTI entry is the type descriptor of `a_decorated`.
             */
            template <class T>
            void rtti(const std::string_view a_decorated, const T& a_id)
            {
                if (!problem.empty()) {
                    return;
                }
                const std::uintptr_t descriptor = resolve(a_id);
                if (descriptor == 0) {
                    ++withoutId;
                    return;
                }
                const auto name = readText(descriptor + TYPE_DESCRIPTOR_NAME_OFFSET);
                if (!name || *name != a_decorated) {
                    problem = std::format("RTTI {}: {:#x} holds {}", a_decorated, descriptor, name ? *name : "nothing readable");
                } else {
                    ++rttis;
                }
            }
        };

        Step checkTables(Context& ctx)
        {
            Checked checked;
            checked.rtti(".?AUConfirmResetCallback@BNETSystem@@", RE::RTTI::BNETSystem__ConfirmResetCallback);
            checked.rtti(".?AVdownload@BSBNETFile@BSPlatform@@", RE::RTTI::BSPlatform__BSBNETFile__download);
            checked.rtti(".?AVBSMarketplaceUploader@BSPlatform@@", RE::RTTI::BSPlatform__BSMarketplaceUploader);
            checked.rtti(".?AVBSTerminatedCallback@BSPlatform@@", RE::RTTI::BSPlatform__BSTerminatedCallback);
            checked.rtti(".?AVBSUserContent@BSPlatform@@", RE::RTTI::BSPlatform__BSUserContent);
            checked.rtti(".?AVBSUserContentCollection@BSPlatform@@", RE::RTTI::BSPlatform__BSUserContentCollection);
            checked.rtti(".?AVBSUserContentOperations@BSPlatform@@", RE::RTTI::BSPlatform__BSUserContentOperations);
            checked.rtti(".?AVBSUserContentSearcherAgent@BSPlatform@@", RE::RTTI::BSPlatform__BSUserContentSearcherAgent);
            checked.rtti(".?AVEventSink@HeartBeat@ClientBIMetrics@@", RE::RTTI::ClientBIMetrics__HeartBeat__EventSink);
            checked.rtti(".?AVImplementation@PrebuiltHTTPSPost@ClientBIMetrics@@", RE::RTTI::ClientBIMetrics__PrebuiltHTTPSPost__Implementation);
            checked.rtti(".?AVCurlHTTPSPost@ClientBIPrebuiltHTTPSPostPrivate@@", RE::RTTI::ClientBIPrebuiltHTTPSPostPrivate__CurlHTTPSPost);
            checked.rtti(".?AUOpenVisitCreationClubCallback@DLCPurchased@@", RE::RTTI::DLCPurchased__OpenVisitCreationClubCallback);
            checked.rtti(".?AUPurchasedDLCDialogCallback@DLCPurchased@@", RE::RTTI::DLCPurchased__PurchasedDLCDialogCallback);
            checked.rtti(".?AUAsyncModRequest@LoginPortal@@", RE::RTTI::LoginPortal__AsyncModRequest);
            checked.rtti(".?AUErrorMessageCallback@LoginPortal@@", RE::RTTI::LoginPortal__ErrorMessageCallback);
            checked.rtti(".?AUGetIntRequest@LoginPortal@@", RE::RTTI::LoginPortal__GetIntRequest);
            checked.rtti(".?AUSavedGFxValueRequest@LoginPortal@@", RE::RTTI::LoginPortal__SavedGFxValueRequest);
            checked.rtti(".?AUStringStringRequest@LoginPortal@@", RE::RTTI::LoginPortal__StringStringRequest);
            checked.rtti(".?AUServerStatusDialogCallback@serverStatus@LoginPortal@@", RE::RTTI::LoginPortal__serverStatus__ServerStatusDialogCallback);
            checked.rtti(".?AUgameActiveListener@MarketplaceGameState@@", RE::RTTI::MarketplaceGameState__gameActiveListener);
            checked.rtti(".?AUOkMessageCallback@MarketplaceMessages@@", RE::RTTI::MarketplaceMessages__OkMessageCallback);
            checked.rtti(".?AUyesNoMessageCallback@MarketplaceMessages@@", RE::RTTI::MarketplaceMessages__yesNoMessageCallback);
            checked.rtti(".?AUAsyncModRequest@ModManager@@", RE::RTTI::ModManager__AsyncModRequest);
            checked.rtti(".?AUCategorySearchRequest@ModManager@@", RE::RTTI::ModManager__CategorySearchRequest);
            checked.rtti(".?AUCloseModManager_ConfirmCallback@ModManager@@", RE::RTTI::ModManager__CloseModManager_ConfirmCallback);
            checked.rtti(".?AUDeleteAllMods_ConfirmCallback@ModManager@@", RE::RTTI::ModManager__DeleteAllMods_ConfirmCallback);
            checked.rtti(".?AUDeleteLibraryMod_ConfirmCallback@ModManager@@", RE::RTTI::ModManager__DeleteLibraryMod_ConfirmCallback);
            checked.rtti(".?AUDeleteMod_ConfirmCallback@ModManager@@", RE::RTTI::ModManager__DeleteMod_ConfirmCallback);
            checked.rtti(".?AUDownloadImageRequest@ModManager@@", RE::RTTI::ModManager__DownloadImageRequest);
            checked.rtti(".?AUDownloadModRequest@ModManager@@", RE::RTTI::ModManager__DownloadModRequest);
            checked.rtti(".?AUErrorMessageCallback@ModManager@@", RE::RTTI::ModManager__ErrorMessageCallback);
            checked.rtti(".?AUGetDependencyRequest@ModManager@@", RE::RTTI::ModManager__GetDependencyRequest);
            checked.rtti(".?AUGetDetailsRequest@ModManager@@", RE::RTTI::ModManager__GetDetailsRequest);
            checked.rtti(".?AUGetIntRequest@ModManager@@", RE::RTTI::ModManager__GetIntRequest);
            checked.rtti(".?AUModsChanged_ConfirmResetCallback@ModManager@@", RE::RTTI::ModManager__ModsChanged_ConfirmResetCallback);
            checked.rtti(".?AUReportMod_CategoryCallback@ModManager@@", RE::RTTI::ModManager__ReportMod_CategoryCallback);
            checked.rtti(".?AUReportMod_ConfirmCallback@ModManager@@", RE::RTTI::ModManager__ReportMod_ConfirmCallback);
            checked.rtti(".?AUSavedGFxValueRequest@ModManager@@", RE::RTTI::ModManager__SavedGFxValueRequest);
            checked.rtti(".?AUStringStringRequest@ModManager@@", RE::RTTI::ModManager__StringStringRequest);
            checked.rtti(".?AUServerStatusDialogCallback@serverStatus@ModManager@@", RE::RTTI::ModManager__serverStatus__ServerStatusDialogCallback);
            checked.rtti(".?AUAsyncModRequest@ModManager_Priv@@", RE::RTTI::ModManager_Priv__AsyncModRequest);
            checked.rtti(".?AUCategorySearchRequest@ModManager_Priv@@", RE::RTTI::ModManager_Priv__CategorySearchRequest);
            checked.rtti(".?AUCloseModManager_ConfirmCallback@ModManager_Priv@@", RE::RTTI::ModManager_Priv__CloseModManager_ConfirmCallback);
            checked.rtti(".?AUDeleteAllMods_ConfirmCallback@ModManager_Priv@@", RE::RTTI::ModManager_Priv__DeleteAllMods_ConfirmCallback);
            checked.rtti(".?AUDeleteLibraryMod_ConfirmCallback@ModManager_Priv@@", RE::RTTI::ModManager_Priv__DeleteLibraryMod_ConfirmCallback);
            checked.rtti(".?AUDeleteMod_ConfirmCallback@ModManager_Priv@@", RE::RTTI::ModManager_Priv__DeleteMod_ConfirmCallback);
            checked.rtti(".?AUDownloadImageRequest@ModManager_Priv@@", RE::RTTI::ModManager_Priv__DownloadImageRequest);
            checked.rtti(".?AUDownloadModRequest@ModManager_Priv@@", RE::RTTI::ModManager_Priv__DownloadModRequest);
            checked.rtti(".?AUGetDetailsRequest@ModManager_Priv@@", RE::RTTI::ModManager_Priv__GetDetailsRequest);
            checked.rtti(".?AUModsChanged_ConfirmResetCallback@ModManager_Priv@@", RE::RTTI::ModManager_Priv__ModsChanged_ConfirmResetCallback);
            checked.rtti(".?AUReportMod_CategoryCallback@ModManager_Priv@@", RE::RTTI::ModManager_Priv__ReportMod_CategoryCallback);
            checked.rtti(".?AUReportMod_ConfirmCallback@ModManager_Priv@@", RE::RTTI::ModManager_Priv__ReportMod_ConfirmCallback);
            checked.rtti(".?AUBNetParentalControlCallback@StartMenuBase@@", RE::RTTI::StartMenuBase__BNetParentalControlCallback);
            checked.rtti(".?AVUI_detailsPage@@", RE::RTTI::UI_detailsPage);
            checked.rtti(".?AVOnSale@UI_detailsPage@@", RE::RTTI::UI_detailsPage__OnSale);
            checked.rtti(".?AVUI_element@@", RE::RTTI::UI_element);
            checked.rtti(".?AVUI_listEntry@@", RE::RTTI::UI_listEntry);
            checked.rtti(".?AVOnSale@UI_listEntry@@", RE::RTTI::UI_listEntry__OnSale);
            checked.rtti(".?AVUI_page@@", RE::RTTI::UI_page);
            checked.rtti(".?AVAcceptLegalDocumentsRequest@bnet@@", RE::RTTI::bnet__AcceptLegalDocumentsRequest);
            checked.rtti(".?AVAccountAuthenticationRequest@bnet@@", RE::RTTI::bnet__AccountAuthenticationRequest);
            checked.rtti(".?AVAccountDeletionRequest@bnet@@", RE::RTTI::bnet__AccountDeletionRequest);
            checked.rtti(".?AVAccountExternalAuthenticationRequest@bnet@@", RE::RTTI::bnet__AccountExternalAuthenticationRequest);
            checked.rtti(".?AVAccountInternalAuthenticationRequest@bnet@@", RE::RTTI::bnet__AccountInternalAuthenticationRequest);
            checked.rtti(".?AVAccountLinkingRequest@bnet@@", RE::RTTI::bnet__AccountLinkingRequest);
            checked.rtti(".?AVAccountQuickCreateFlow@bnet@@", RE::RTTI::bnet__AccountQuickCreateFlow);
            checked.rtti(".?AVAccountQuickCreationRequest@bnet@@", RE::RTTI::bnet__AccountQuickCreationRequest);
            checked.rtti(".?AVAccountUnlinkingRequest@bnet@@", RE::RTTI::bnet__AccountUnlinkingRequest);
            checked.rtti(".?AVAddFingerprintRequest@bnet@@", RE::RTTI::bnet__AddFingerprintRequest);
            checked.rtti(".?AVAsyncOperationProxy@bnet@@", RE::RTTI::bnet__AsyncOperationProxy);
            checked.rtti(".?AVAuthenticationFlow@bnet@@", RE::RTTI::bnet__AuthenticationFlow);
            checked.rtti(".?AVBaseCallback@bnet@@", RE::RTTI::bnet__BaseCallback);
            checked.rtti(".?AVBaseFileDownloader@bnet@@", RE::RTTI::bnet__BaseFileDownloader);
            checked.rtti(".?AVBaseHttpRequest@bnet@@", RE::RTTI::bnet__BaseHttpRequest);
            checked.rtti(".?AVCdpAuthenticationRequest@bnet@@", RE::RTTI::bnet__CdpAuthenticationRequest);
            checked.rtti(".?AVCdpFileInfoRequest@bnet@@", RE::RTTI::bnet__CdpFileInfoRequest);
            checked.rtti(".?AVCdpKeyRequest@bnet@@", RE::RTTI::bnet__CdpKeyRequest);
            checked.rtti(".?AVChunkedUploadFlow@bnet@@", RE::RTTI::bnet__ChunkedUploadFlow);
            checked.rtti(".?AVDownloadFlow@bnet@@", RE::RTTI::bnet__DownloadFlow);
            checked.rtti(".?AVEmptyTerminationCB@bnet@@", RE::RTTI::bnet__EmptyTerminationCB);
            checked.rtti(".?AVExternalAuthenticationFlow@bnet@@", RE::RTTI::bnet__ExternalAuthenticationFlow);
            checked.rtti(".?AVFileDownloader@bnet@@", RE::RTTI::bnet__FileDownloader);
            checked.rtti(".?AVFreeLessHeap@bnet@@", RE::RTTI::bnet__FreeLessHeap);
            checked.rtti(".?AVHttpTransport@bnet@@", RE::RTTI::bnet__HttpTransport);
            checked.rtti(".?AVIDownloader@bnet@@", RE::RTTI::bnet__IDownloader);
            checked.rtti(".?AVIHeap@bnet@@", RE::RTTI::bnet__IHeap);
            checked.rtti(".?AVIHttpConnectionProvider@bnet@@", RE::RTTI::bnet__IHttpConnectionProvider);
            checked.rtti(".?AVIUgcUploader@bnet@@", RE::RTTI::bnet__IUgcUploader);
            checked.rtti(".?AVInternalAuthenticationFlow@bnet@@", RE::RTTI::bnet__InternalAuthenticationFlow);
            checked.rtti(".?AVJob@bnet@@", RE::RTTI::bnet__Job);
            checked.rtti(".?AVListLegalDocumentsFlow@bnet@@", RE::RTTI::bnet__ListLegalDocumentsFlow);
            checked.rtti(".?AVListRequiredLegalDocumentsRequest@bnet@@", RE::RTTI::bnet__ListRequiredLegalDocumentsRequest);
            checked.rtti(".?AVMockHttpTransport@bnet@@", RE::RTTI::bnet__MockHttpTransport);
            checked.rtti(".?AUBaseUpdatePreferenceInfo@Mods@bnet@@", RE::RTTI::bnet__Mods__BaseUpdatePreferenceInfo);
            checked.rtti(".?AUUpdateContentPreferenceInfo@Mods@bnet@@", RE::RTTI::bnet__Mods__UpdateContentPreferenceInfo);
            checked.rtti(".?AVNetwork@bnet@@", RE::RTTI::bnet__Network);
            checked.rtti(".?AVNetworkLoop@bnet@@", RE::RTTI::bnet__NetworkLoop);
            checked.rtti(".?AVTokenUpgradeRequest@bnet@@", RE::RTTI::bnet__TokenUpgradeRequest);
            checked.rtti(".?AVUgcArgLessRequest@bnet@@", RE::RTTI::bnet__UgcArgLessRequest);
            checked.rtti(".?AVUgcBrowseRequest@bnet@@", RE::RTTI::bnet__UgcBrowseRequest);
            checked.rtti(".?AVUgcCancelUploadRequest@bnet@@", RE::RTTI::bnet__UgcCancelUploadRequest);
            checked.rtti(".?AVUgcCategoryCountRequest@bnet@@", RE::RTTI::bnet__UgcCategoryCountRequest);
            checked.rtti(".?AVUgcChunkUploadRequest@bnet@@", RE::RTTI::bnet__UgcChunkUploadRequest);
            checked.rtti(".?AVUgcChunkedUploadCompletionRequest@bnet@@", RE::RTTI::bnet__UgcChunkedUploadCompletionRequest);
            checked.rtti(".?AVUgcChunkedUploadInitiationRequest@bnet@@", RE::RTTI::bnet__UgcChunkedUploadInitiationRequest);
            checked.rtti(".?AVUgcCommentCreationRequest@bnet@@", RE::RTTI::bnet__UgcCommentCreationRequest);
            checked.rtti(".?AVUgcContentRequest@bnet@@", RE::RTTI::bnet__UgcContentRequest);
            checked.rtti(".?AVUgcContentUploadDetailsRequest@bnet@@", RE::RTTI::bnet__UgcContentUploadDetailsRequest);
            checked.rtti(".?AVUgcContentUploadRequest@bnet@@", RE::RTTI::bnet__UgcContentUploadRequest);
            checked.rtti(".?AVUgcCreationRequest@bnet@@", RE::RTTI::bnet__UgcCreationRequest);
            checked.rtti(".?AVUgcEditRequest@bnet@@", RE::RTTI::bnet__UgcEditRequest);
            checked.rtti(".?AVUgcFlagRequest@bnet@@", RE::RTTI::bnet__UgcFlagRequest);
            checked.rtti(".?AVUgcListBlacklistedRequest@bnet@@", RE::RTTI::bnet__UgcListBlacklistedRequest);
            checked.rtti(".?AVUgcListCategoriesRequest@bnet@@", RE::RTTI::bnet__UgcListCategoriesRequest);
            checked.rtti(".?AVUgcListCommentRequest@bnet@@", RE::RTTI::bnet__UgcListCommentRequest);
            checked.rtti(".?AVUgcListContentRequest@bnet@@", RE::RTTI::bnet__UgcListContentRequest);
            checked.rtti(".?AVUgcListFollowedAuthorRequest@bnet@@", RE::RTTI::bnet__UgcListFollowedAuthorRequest);
            checked.rtti(".?AVUgcListNotificationRequest@bnet@@", RE::RTTI::bnet__UgcListNotificationRequest);
            checked.rtti(".?AVUgcNotificationAcknowledgeRequest@bnet@@", RE::RTTI::bnet__UgcNotificationAcknowledgeRequest);
            checked.rtti(".?AVUgcPreviewUploadRequest@bnet@@", RE::RTTI::bnet__UgcPreviewUploadRequest);
            checked.rtti(".?AVUgcQueryRequest@bnet@@", RE::RTTI::bnet__UgcQueryRequest);
            checked.rtti(".?AVUgcRateRequest@bnet@@", RE::RTTI::bnet__UgcRateRequest);
            checked.rtti(".?AVUnlinkAccountFlow@bnet@@", RE::RTTI::bnet__UnlinkAccountFlow);
            checked.rtti(".?AVUsernameValidationRequest@bnet@@", RE::RTTI::bnet__UsernameValidationRequest);
            checked.rtti(".?AVVerifyFingerprintRequest@bnet@@", RE::RTTI::bnet__VerifyFingerprintRequest);
            checked.rtti(".?AVVerifyLinkRequest@bnet@@", RE::RTTI::bnet__VerifyLinkRequest);
            checked.rtti(".?AVWinHttpTransport@bnet@@", RE::RTTI::bnet__WinHttpTransport);
            checked.rtti(".?AVComposite@_detail@bnet@@", RE::RTTI::bnet___detail__Composite);
            checked.rtti(".?AVAsyncOperation@_impl@bnet@@", RE::RTTI::bnet___impl__AsyncOperation);
            checked.rtti(".?AVIPool@_impl@bnet@@", RE::RTTI::bnet___impl__IPool);
            checked.rtti(".?AVRefCount@_impl@bnet@@", RE::RTTI::bnet___impl__RefCount);
            checked.rtti(".?AVSharedMutex@_impl@bnet@@", RE::RTTI::bnet___impl__SharedMutex);
            checked.rtti(".?AVAsyncOperation@impl@bnet@@", RE::RTTI::bnet__impl__AsyncOperation);
            checked.rtti(".?AVBaseRequestImpl@client@bps@@", RE::RTTI::bps__client__BaseRequestImpl);
            checked.rtti(".?AVServices@client@bps@@", RE::RTTI::bps__client__Services);
            checked.entry(".?AUConfirmResetCallback@BNETSystem@@", RE::VTABLE::BNETSystem__ConfirmResetCallback);
            checked.entry(".?AVdownload@BSBNETFile@BSPlatform@@", RE::VTABLE::BSPlatform__BSBNETFile__download);
            checked.entry(".?AVBSMarketplaceUploader@BSPlatform@@", RE::VTABLE::BSPlatform__BSMarketplaceUploader);
            checked.entry(".?AVBSTerminatedCallback@BSPlatform@@", RE::VTABLE::BSPlatform__BSTerminatedCallback);
            checked.entry(".?AVBSUserContent@BSPlatform@@", RE::VTABLE::BSPlatform__BSUserContent);
            checked.entry(".?AVBSUserContentCollection@BSPlatform@@", RE::VTABLE::BSPlatform__BSUserContentCollection);
            checked.entry(".?AVBSUserContentOperations@BSPlatform@@", RE::VTABLE::BSPlatform__BSUserContentOperations);
            checked.entry(".?AVBSUserContentSearcherAgent@BSPlatform@@", RE::VTABLE::BSPlatform__BSUserContentSearcherAgent);
            checked.entry(".?AVEventSink@HeartBeat@ClientBIMetrics@@", RE::VTABLE::ClientBIMetrics__HeartBeat__EventSink);
            checked.entry(".?AVCurlHTTPSPost@ClientBIPrebuiltHTTPSPostPrivate@@", RE::VTABLE::ClientBIPrebuiltHTTPSPostPrivate__CurlHTTPSPost);
            checked.entry(".?AUOpenVisitCreationClubCallback@DLCPurchased@@", RE::VTABLE::DLCPurchased__OpenVisitCreationClubCallback);
            checked.entry(".?AUPurchasedDLCDialogCallback@DLCPurchased@@", RE::VTABLE::DLCPurchased__PurchasedDLCDialogCallback);
            checked.entry(".?AUAsyncModRequest@LoginPortal@@", RE::VTABLE::LoginPortal__AsyncModRequest);
            checked.entry(".?AUErrorMessageCallback@LoginPortal@@", RE::VTABLE::LoginPortal__ErrorMessageCallback);
            checked.entry(".?AUGetIntRequest@LoginPortal@@", RE::VTABLE::LoginPortal__GetIntRequest);
            checked.entry(".?AUSavedGFxValueRequest@LoginPortal@@", RE::VTABLE::LoginPortal__SavedGFxValueRequest);
            checked.entry(".?AUStringStringRequest@LoginPortal@@", RE::VTABLE::LoginPortal__StringStringRequest);
            checked.entry(".?AUServerStatusDialogCallback@serverStatus@LoginPortal@@", RE::VTABLE::LoginPortal__serverStatus__ServerStatusDialogCallback);
            checked.entry(".?AUgameActiveListener@MarketplaceGameState@@", RE::VTABLE::MarketplaceGameState__gameActiveListener);
            checked.entry(".?AUOkMessageCallback@MarketplaceMessages@@", RE::VTABLE::MarketplaceMessages__OkMessageCallback);
            checked.entry(".?AUyesNoMessageCallback@MarketplaceMessages@@", RE::VTABLE::MarketplaceMessages__yesNoMessageCallback);
            checked.entry(".?AUAsyncModRequest@ModManager@@", RE::VTABLE::ModManager__AsyncModRequest);
            checked.entry(".?AUCategorySearchRequest@ModManager@@", RE::VTABLE::ModManager__CategorySearchRequest);
            checked.entry(".?AUCloseModManager_ConfirmCallback@ModManager@@", RE::VTABLE::ModManager__CloseModManager_ConfirmCallback);
            checked.entry(".?AUDeleteAllMods_ConfirmCallback@ModManager@@", RE::VTABLE::ModManager__DeleteAllMods_ConfirmCallback);
            checked.entry(".?AUDeleteLibraryMod_ConfirmCallback@ModManager@@", RE::VTABLE::ModManager__DeleteLibraryMod_ConfirmCallback);
            checked.entry(".?AUDeleteMod_ConfirmCallback@ModManager@@", RE::VTABLE::ModManager__DeleteMod_ConfirmCallback);
            checked.entry(".?AUDownloadImageRequest@ModManager@@", RE::VTABLE::ModManager__DownloadImageRequest);
            checked.entry(".?AUDownloadModRequest@ModManager@@", RE::VTABLE::ModManager__DownloadModRequest);
            checked.entry(".?AUErrorMessageCallback@ModManager@@", RE::VTABLE::ModManager__ErrorMessageCallback);
            checked.entry(".?AUGetDependencyRequest@ModManager@@", RE::VTABLE::ModManager__GetDependencyRequest);
            checked.entry(".?AUGetDetailsRequest@ModManager@@", RE::VTABLE::ModManager__GetDetailsRequest);
            checked.entry(".?AUGetIntRequest@ModManager@@", RE::VTABLE::ModManager__GetIntRequest);
            checked.entry(".?AUModsChanged_ConfirmResetCallback@ModManager@@", RE::VTABLE::ModManager__ModsChanged_ConfirmResetCallback);
            checked.entry(".?AUReportMod_CategoryCallback@ModManager@@", RE::VTABLE::ModManager__ReportMod_CategoryCallback);
            checked.entry(".?AUReportMod_ConfirmCallback@ModManager@@", RE::VTABLE::ModManager__ReportMod_ConfirmCallback);
            checked.entry(".?AUSavedGFxValueRequest@ModManager@@", RE::VTABLE::ModManager__SavedGFxValueRequest);
            checked.entry(".?AUStringStringRequest@ModManager@@", RE::VTABLE::ModManager__StringStringRequest);
            checked.entry(".?AUServerStatusDialogCallback@serverStatus@ModManager@@", RE::VTABLE::ModManager__serverStatus__ServerStatusDialogCallback);
            checked.entry(".?AUAsyncModRequest@ModManager_Priv@@", RE::VTABLE::ModManager_Priv__AsyncModRequest);
            checked.entry(".?AUCategorySearchRequest@ModManager_Priv@@", RE::VTABLE::ModManager_Priv__CategorySearchRequest);
            checked.entry(".?AUCloseModManager_ConfirmCallback@ModManager_Priv@@", RE::VTABLE::ModManager_Priv__CloseModManager_ConfirmCallback);
            checked.entry(".?AUDeleteAllMods_ConfirmCallback@ModManager_Priv@@", RE::VTABLE::ModManager_Priv__DeleteAllMods_ConfirmCallback);
            checked.entry(".?AUDeleteLibraryMod_ConfirmCallback@ModManager_Priv@@", RE::VTABLE::ModManager_Priv__DeleteLibraryMod_ConfirmCallback);
            checked.entry(".?AUDeleteMod_ConfirmCallback@ModManager_Priv@@", RE::VTABLE::ModManager_Priv__DeleteMod_ConfirmCallback);
            checked.entry(".?AUDownloadImageRequest@ModManager_Priv@@", RE::VTABLE::ModManager_Priv__DownloadImageRequest);
            checked.entry(".?AUDownloadModRequest@ModManager_Priv@@", RE::VTABLE::ModManager_Priv__DownloadModRequest);
            checked.entry(".?AUGetDetailsRequest@ModManager_Priv@@", RE::VTABLE::ModManager_Priv__GetDetailsRequest);
            checked.entry(".?AUModsChanged_ConfirmResetCallback@ModManager_Priv@@", RE::VTABLE::ModManager_Priv__ModsChanged_ConfirmResetCallback);
            checked.entry(".?AUReportMod_CategoryCallback@ModManager_Priv@@", RE::VTABLE::ModManager_Priv__ReportMod_CategoryCallback);
            checked.entry(".?AUReportMod_ConfirmCallback@ModManager_Priv@@", RE::VTABLE::ModManager_Priv__ReportMod_ConfirmCallback);
            checked.entry(".?AUBNetParentalControlCallback@StartMenuBase@@", RE::VTABLE::StartMenuBase__BNetParentalControlCallback);
            checked.entry(".?AVUI_detailsPage@@", RE::VTABLE::UI_detailsPage);
            checked.entry(".?AVOnSale@UI_detailsPage@@", RE::VTABLE::UI_detailsPage__OnSale);
            checked.entry(".?AVUI_element@@", RE::VTABLE::UI_element);
            checked.entry(".?AVUI_listEntry@@", RE::VTABLE::UI_listEntry);
            checked.entry(".?AVOnSale@UI_listEntry@@", RE::VTABLE::UI_listEntry__OnSale);
            checked.entry(".?AVUI_page@@", RE::VTABLE::UI_page);
            checked.entry(".?AVAcceptLegalDocumentsRequest@bnet@@", RE::VTABLE::bnet__AcceptLegalDocumentsRequest);
            checked.entry(".?AVAccountAuthenticationRequest@bnet@@", RE::VTABLE::bnet__AccountAuthenticationRequest);
            checked.entry(".?AVAccountDeletionRequest@bnet@@", RE::VTABLE::bnet__AccountDeletionRequest);
            checked.entry(".?AVAccountExternalAuthenticationRequest@bnet@@", RE::VTABLE::bnet__AccountExternalAuthenticationRequest);
            checked.entry(".?AVAccountInternalAuthenticationRequest@bnet@@", RE::VTABLE::bnet__AccountInternalAuthenticationRequest);
            checked.entry(".?AVAccountLinkingRequest@bnet@@", RE::VTABLE::bnet__AccountLinkingRequest);
            checked.entry(".?AVAccountQuickCreateFlow@bnet@@", RE::VTABLE::bnet__AccountQuickCreateFlow);
            checked.entry(".?AVAccountQuickCreationRequest@bnet@@", RE::VTABLE::bnet__AccountQuickCreationRequest);
            checked.entry(".?AVAccountUnlinkingRequest@bnet@@", RE::VTABLE::bnet__AccountUnlinkingRequest);
            checked.entry(".?AVAddFingerprintRequest@bnet@@", RE::VTABLE::bnet__AddFingerprintRequest);
            checked.entry(".?AVAsyncOperationProxy@bnet@@", RE::VTABLE::bnet__AsyncOperationProxy);
            checked.entry(".?AVAuthenticationFlow@bnet@@", RE::VTABLE::bnet__AuthenticationFlow);
            checked.entry(".?AVBaseCallback@bnet@@", RE::VTABLE::bnet__BaseCallback);
            checked.entry(".?AVBaseFileDownloader@bnet@@", RE::VTABLE::bnet__BaseFileDownloader);
            checked.entry(".?AVBaseHttpRequest@bnet@@", RE::VTABLE::bnet__BaseHttpRequest);
            checked.entry(".?AVCdpAuthenticationRequest@bnet@@", RE::VTABLE::bnet__CdpAuthenticationRequest);
            checked.entry(".?AVCdpFileInfoRequest@bnet@@", RE::VTABLE::bnet__CdpFileInfoRequest);
            checked.entry(".?AVCdpKeyRequest@bnet@@", RE::VTABLE::bnet__CdpKeyRequest);
            checked.entry(".?AVChunkedUploadFlow@bnet@@", RE::VTABLE::bnet__ChunkedUploadFlow);
            checked.entry(".?AVDownloadFlow@bnet@@", RE::VTABLE::bnet__DownloadFlow);
            checked.entry(".?AVEmptyTerminationCB@bnet@@", RE::VTABLE::bnet__EmptyTerminationCB);
            checked.entry(".?AVExternalAuthenticationFlow@bnet@@", RE::VTABLE::bnet__ExternalAuthenticationFlow);
            checked.entry(".?AVFileDownloader@bnet@@", RE::VTABLE::bnet__FileDownloader);
            checked.entry(".?AVFreeLessHeap@bnet@@", RE::VTABLE::bnet__FreeLessHeap);
            checked.entry(".?AVHttpTransport@bnet@@", RE::VTABLE::bnet__HttpTransport);
            checked.entry(".?AVIDownloader@bnet@@", RE::VTABLE::bnet__IDownloader);
            checked.entry(".?AVIHeap@bnet@@", RE::VTABLE::bnet__IHeap);
            checked.entry(".?AVIHttpConnectionProvider@bnet@@", RE::VTABLE::bnet__IHttpConnectionProvider);
            checked.entry(".?AVIUgcUploader@bnet@@", RE::VTABLE::bnet__IUgcUploader);
            checked.entry(".?AVInternalAuthenticationFlow@bnet@@", RE::VTABLE::bnet__InternalAuthenticationFlow);
            checked.entry(".?AVJob@bnet@@", RE::VTABLE::bnet__Job);
            checked.entry(".?AVListLegalDocumentsFlow@bnet@@", RE::VTABLE::bnet__ListLegalDocumentsFlow);
            checked.entry(".?AVListRequiredLegalDocumentsRequest@bnet@@", RE::VTABLE::bnet__ListRequiredLegalDocumentsRequest);
            checked.entry(".?AVMockHttpTransport@bnet@@", RE::VTABLE::bnet__MockHttpTransport);
            checked.entry(".?AUBaseUpdatePreferenceInfo@Mods@bnet@@", RE::VTABLE::bnet__Mods__BaseUpdatePreferenceInfo);
            checked.entry(".?AUUpdateContentPreferenceInfo@Mods@bnet@@", RE::VTABLE::bnet__Mods__UpdateContentPreferenceInfo);
            checked.entry(".?AVNetwork@bnet@@", RE::VTABLE::bnet__Network);
            checked.entry(".?AVNetworkLoop@bnet@@", RE::VTABLE::bnet__NetworkLoop);
            checked.entry(".?AVTokenUpgradeRequest@bnet@@", RE::VTABLE::bnet__TokenUpgradeRequest);
            checked.entry(".?AVUgcArgLessRequest@bnet@@", RE::VTABLE::bnet__UgcArgLessRequest);
            checked.entry(".?AVUgcBrowseRequest@bnet@@", RE::VTABLE::bnet__UgcBrowseRequest);
            checked.entry(".?AVUgcCancelUploadRequest@bnet@@", RE::VTABLE::bnet__UgcCancelUploadRequest);
            checked.entry(".?AVUgcCategoryCountRequest@bnet@@", RE::VTABLE::bnet__UgcCategoryCountRequest);
            checked.entry(".?AVUgcChunkUploadRequest@bnet@@", RE::VTABLE::bnet__UgcChunkUploadRequest);
            checked.entry(".?AVUgcChunkedUploadCompletionRequest@bnet@@", RE::VTABLE::bnet__UgcChunkedUploadCompletionRequest);
            checked.entry(".?AVUgcChunkedUploadInitiationRequest@bnet@@", RE::VTABLE::bnet__UgcChunkedUploadInitiationRequest);
            checked.entry(".?AVUgcCommentCreationRequest@bnet@@", RE::VTABLE::bnet__UgcCommentCreationRequest);
            checked.entry(".?AVUgcContentRequest@bnet@@", RE::VTABLE::bnet__UgcContentRequest);
            checked.entry(".?AVUgcContentUploadDetailsRequest@bnet@@", RE::VTABLE::bnet__UgcContentUploadDetailsRequest);
            checked.entry(".?AVUgcContentUploadRequest@bnet@@", RE::VTABLE::bnet__UgcContentUploadRequest);
            checked.entry(".?AVUgcCreationRequest@bnet@@", RE::VTABLE::bnet__UgcCreationRequest);
            checked.entry(".?AVUgcEditRequest@bnet@@", RE::VTABLE::bnet__UgcEditRequest);
            checked.entry(".?AVUgcFlagRequest@bnet@@", RE::VTABLE::bnet__UgcFlagRequest);
            checked.entry(".?AVUgcListBlacklistedRequest@bnet@@", RE::VTABLE::bnet__UgcListBlacklistedRequest);
            checked.entry(".?AVUgcListCategoriesRequest@bnet@@", RE::VTABLE::bnet__UgcListCategoriesRequest);
            checked.entry(".?AVUgcListCommentRequest@bnet@@", RE::VTABLE::bnet__UgcListCommentRequest);
            checked.entry(".?AVUgcListContentRequest@bnet@@", RE::VTABLE::bnet__UgcListContentRequest);
            checked.entry(".?AVUgcListFollowedAuthorRequest@bnet@@", RE::VTABLE::bnet__UgcListFollowedAuthorRequest);
            checked.entry(".?AVUgcListNotificationRequest@bnet@@", RE::VTABLE::bnet__UgcListNotificationRequest);
            checked.entry(".?AVUgcNotificationAcknowledgeRequest@bnet@@", RE::VTABLE::bnet__UgcNotificationAcknowledgeRequest);
            checked.entry(".?AVUgcPreviewUploadRequest@bnet@@", RE::VTABLE::bnet__UgcPreviewUploadRequest);
            checked.entry(".?AVUgcQueryRequest@bnet@@", RE::VTABLE::bnet__UgcQueryRequest);
            checked.entry(".?AVUgcRateRequest@bnet@@", RE::VTABLE::bnet__UgcRateRequest);
            checked.entry(".?AVUnlinkAccountFlow@bnet@@", RE::VTABLE::bnet__UnlinkAccountFlow);
            checked.entry(".?AVUsernameValidationRequest@bnet@@", RE::VTABLE::bnet__UsernameValidationRequest);
            checked.entry(".?AVVerifyFingerprintRequest@bnet@@", RE::VTABLE::bnet__VerifyFingerprintRequest);
            checked.entry(".?AVVerifyLinkRequest@bnet@@", RE::VTABLE::bnet__VerifyLinkRequest);
            checked.entry(".?AVWinHttpTransport@bnet@@", RE::VTABLE::bnet__WinHttpTransport);
            checked.entry(".?AVComposite@_detail@bnet@@", RE::VTABLE::bnet___detail__Composite);
            checked.entry(".?AVAsyncOperation@_impl@bnet@@", RE::VTABLE::bnet___impl__AsyncOperation);
            checked.entry(".?AVIPool@_impl@bnet@@", RE::VTABLE::bnet___impl__IPool);
            checked.entry(".?AVRefCount@_impl@bnet@@", RE::VTABLE::bnet___impl__RefCount);
            checked.entry(".?AVSharedMutex@_impl@bnet@@", RE::VTABLE::bnet___impl__SharedMutex);
            checked.entry(".?AVAsyncOperation@impl@bnet@@", RE::VTABLE::bnet__impl__AsyncOperation);
            checked.entry(".?AVBaseRequestImpl@client@bps@@", RE::VTABLE::bps__client__BaseRequestImpl);
            checked.entry(".?AVServices@client@bps@@", RE::VTABLE::bps__client__Services);
            ctx.note("rtti", std::to_string(checked.rttis));
            ctx.note("vtables", std::to_string(checked.vtables));
            ctx.note("no ID on this runtime", std::to_string(checked.withoutId));
            if (!checked.problem.empty()) {
                return Step::fail(checked.problem);
            }
            return Step::pass(std::format("{} type descriptors and {} vtables are their class's, {} entries have no ID here", checked.rttis, checked.vtables, checked.withoutId));
        }

        // BSTSingletonSDM's instance pointer of BSPlatform::BSBethesdaPlatform: its constructor stores `this` there
        // (1.10.163 967001 +0x2F, VR 0x25F8E6F, 1.10.984 / 1.11.240 2303651 +0x34).
        constexpr REL::RelocationID PLATFORM_SINGLETON{ 599220, 2692016, 599220, 4796136 };
        // bps::client::Services' instance pointer: its constructor (1.11.240 4488240 +0x3C) stores `this` there.
        constexpr REL::RelocationID SERVICES_SINGLETON{ 0, 0, 0, 4796137 };
        // 1.11.240's BSBethesdaPlatform keeps the uploader at +0x1A0 and the content operations at +0x1A8: its
        // initialisation (4497298 +0xA0A .. +0xA57) allocates each 0x10 bytes and constructs it with itself.
        constexpr std::uintptr_t AE_UPLOADER = 0x1A0;
        constexpr std::uintptr_t AE_OPERATIONS = 0x1A8;

        /**
         * The object's vtable is the entry's first and RTTI names the object `a_decorated`.
         */
        template <class T, std::size_t N>
        std::string objectProblem(const void* a_object, const std::array<T, N>& a_vtable, const std::string_view a_decorated)
        {
            const auto vtable = REL::guarded_read<std::uintptr_t>(a_object);
            if (!vtable) {
                return std::format("{}: object {} unreadable", a_decorated, a_object);
            }
            if (*vtable != resolve(a_vtable[0])) {
                return std::format("{}: the object's vtable {:#x} is not the entry's {:#x}", a_decorated, *vtable, resolve(a_vtable[0]));
            }
            const auto name = re::rttiName(a_object);
            if (!name || name->decorated != a_decorated) {
                return std::format("{}: RTTI names the object {}", a_decorated, name ? name->decorated : "nothing");
            }
            return {};
        }

        /**
         * A BSPlatform object BSBethesdaPlatform owns on 1.11.240: its class by vtable and RTTI, and its `platform`
         * member the owner itself. Empty when it holds, "absent" when the platform has not made it.
         */
        template <class T>
        std::string ownedProblem(Context& ctx, const std::uintptr_t a_platform, const std::uintptr_t a_offset, const std::string_view a_decorated, const std::string_view a_key)
        {
            const auto object = REL::guarded_read<T*>(a_platform + a_offset);
            if (!object) {
                return std::format("{}: the platform's +{:#x} unreadable", a_decorated, a_offset);
            }
            if (*object == nullptr) {
                ctx.note(std::string{ a_key }, "not made");
                return "absent";
            }
            if (auto problem = objectProblem(*object, T::VTABLE, a_decorated); !problem.empty()) {
                return problem;
            }
            const auto owner = REL::guarded_read<std::uintptr_t>(&(*object)->platform);
            if (!owner || *owner != a_platform) {
                return std::format("{}: platform member {:#x}, the platform is {:#x}", a_decorated, owner.value_or(0), a_platform);
            }
            ctx.note(std::string{ a_key }, "checked");
            return {};
        }

        Step checkPlatformObjects(Context& ctx)
        {
            const auto platform = REL::guarded_read<std::uintptr_t>(PLATFORM_SINGLETON.address());
            if (!platform || *platform == 0) {
                return Step::skip("BSBethesdaPlatform's singleton is not made in this session");
            }
            ctx.note("platform", std::format("{:#x}", *platform));
            if (auto problem = objectProblem(reinterpret_cast<const void*>(*platform), RE::VTABLE::BSPlatform__BSBethesdaPlatform, ".?AVBSBethesdaPlatform@BSPlatform@@");
                !problem.empty()) {
                return Step::fail(problem);
            }
            int checkedObjects = 1;
            if (REL::Module::IsAE()) {
                for (const auto& problem : { ownedProblem<RE::BSPlatform::BSMarketplaceUploader>(ctx, *platform, AE_UPLOADER, ".?AVBSMarketplaceUploader@BSPlatform@@", "uploader"),
                         ownedProblem<RE::BSPlatform::BSUserContentOperations>(ctx, *platform, AE_OPERATIONS, ".?AVBSUserContentOperations@BSPlatform@@", "operations") }) {
                    if (problem == "absent") {
                        continue;
                    }
                    if (!problem.empty()) {
                        return Step::fail(problem);
                    }
                    ++checkedObjects;
                }
                const auto services = REL::guarded_read<std::uintptr_t>(SERVICES_SINGLETON.address());
                if (services && *services != 0) {
                    if (auto problem = objectProblem(reinterpret_cast<const void*>(*services), RE::VTABLE::bps__client__Services, ".?AVServices@client@bps@@"); !problem.empty()) {
                        return Step::fail(problem);
                    }
                    ctx.note("services", "checked");
                    ++checkedObjects;
                } else {
                    ctx.note("services", "not made");
                }
            }
            return Step::pass(std::format("{} platform objects are their class's", checkedObjects));
        }
    }

    // every RTTI and VTABLE entry the area writes, fixes or declares, through the running game's RTTI
    REBENCH_PROBE("R14", "bnet-table-ids", Safety::Safe,
        {
            .kind = Kind::Read,
            .frameBudget = 10,
            .description = "Every RE::RTTI / RE::VTABLE entry of r14's bnet area: each ID is its class's type descriptor or vtable by RTTI, the parts in order",
        },
        [](Context& ctx) -> Step {
            return checkTables(ctx);
        });

    // the game's own platform objects against the declarations
    REBENCH_PROBE("R14", "bnet-platform-objects", Safety::Safe,
        {
            .kind = Kind::Read,
            .frameBudget = 10,
            .description = "BSBethesdaPlatform's singleton has its vtable by the VTABLE entry and RTTI; on 1.11.240 its uploader and content operations (+0x1A0, +0x1A8) and "
                           "bps::client::Services too, and their platform member is the platform",
        },
        [](Context& ctx) -> Step {
            return checkPlatformObjects(ctx);
        });
}
