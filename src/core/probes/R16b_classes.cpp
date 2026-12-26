// Round 16b (r16b), part classes: the missing RTTI classes declared by their identity. classes-vtable-ids checks every
// RTTI and VTABLE entry of the classes the part declares through the running game's own RTTI. Generated from the exes.

#include <array>
#include <format>
#include <string>

#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

#include "REL/Guarded.h"

namespace re_bench::probe::r16b_classes
{
    namespace
    {
        /**
         * The offset of the base class a vtable is for, from the vtable's complete object locator.
         */
        std::optional<std::uint32_t> baseOffset(const std::uintptr_t vtable)
        {
            const auto locator = REL::guarded_read<std::uintptr_t>(vtable - sizeof(std::uintptr_t));
            const auto col = locator ? REL::guarded_read<RE::RTTI::CompleteObjectLocator>(*locator) : std::nullopt;
            return col ? std::optional{ col->offset } : std::nullopt;
        }

        /**
         * Whether two decorated names name the same type, a class (.?AV) and a struct (.?AU) alike: the key CL declares
         * the type with doesn't change its RTTI entry.
         */
        bool sameType(const std::string_view a_one, const std::string_view a_two)
        {
            const auto body = [](const std::string_view a_name) {
                return a_name.starts_with(".?AV") || a_name.starts_with(".?AU") ? a_name.substr(4) : a_name;
            };
            return body(a_one) == body(a_two);
        }

        /**
         * The decorated name a type descriptor holds at +0x10, or nothing when the address isn't readable.
         */
        std::optional<std::string> descriptorName(const std::uintptr_t descriptor)
        {
            const auto text = REL::guarded_read<std::array<char, 256>>(descriptor + 0x10);
            if (!text) {
                return std::nullopt;
            }
            return std::string(text->data(), strnlen(text->data(), text->size()));
        }

        /**
         * Counts the entries that are their class's by RTTI, and keeps the first that isn't.
         */
        struct Checked
        {
            int vtables = 0;
            int types = 0;
            int withoutId = 0;
            std::string problem;

            /**
             * The RTTI entry is the type descriptor of the class `decorated` names. An ID of 0 (no Address Library
             * ID on this runtime) is counted, not resolved.
             */
            void type(const std::string_view decorated, const REL::RelocationID& id)
            {
                if (!problem.empty()) {
                    return;
                }
                if (id.id() == 0) {
                    ++withoutId;
                    return;
                }
                const auto name = descriptorName(id.address());
                if (!name) {
                    problem = std::format("RTTI {}: ID {} is at no type descriptor", decorated, id.id());
                } else if (!sameType(*name, decorated)) {
                    problem = std::format("RTTI {}: ID {} is the type descriptor of {}", decorated, id.id(), *name);
                } else {
                    ++types;
                }
            }

            /**
             * Each ID of one entry is a vtable of the class `decorated` names, the first for the part at 0, the
             * others in order. An ID of 0 (no Address Library ID on this runtime) is counted, not resolved.
             */
            template <class T, std::size_t N>
            void entry(const std::string_view decorated, const std::array<T, N>& ids)
            {
                std::int64_t last = -1;
                for (std::size_t i = 0; i < N && problem.empty(); ++i) {
                    if (ids[i].id() == 0) {
                        ++withoutId;
                        continue;
                    }
                    const std::uintptr_t vtable = ids[i].address();
                    const auto name = re::rttiName(&vtable);
                    const auto offset = baseOffset(vtable);
                    if (!name || !offset) {
                        problem = std::format("{}[{}]: ID {} is at no vtable", decorated, i, ids[i].id());
                    } else if (!sameType(name->decorated, decorated)) {
                        problem = std::format("{}[{}]: ID {} is the vtable of {}", decorated, i, ids[i].id(), name->decorated);
                    } else if (*offset <= last || (i == 0 && *offset != 0)) {
                        problem = std::format("{}[{}]: ID {} is for the base at {:#x}, after {:#x}", decorated, i, ids[i].id(), *offset, last);
                    } else {
                        last = *offset;
                        ++vtables;
                    }
                }
            }
        };

        Step checkIds(Context& ctx)
        {
            Checked checked;
            checked.type(".?AUView@ArrayOfTuplesImplementation@@", RE::RTTI::ArrayOfTuplesImplementation__View);
            checked.entry(".?AUView@ArrayOfTuplesImplementation@@", RE::VTABLE::ArrayOfTuplesImplementation__View);
            checked.type(".?AVCDX@BGSCombinedCellGeometryDB@@", RE::RTTI::BGSCombinedCellGeometryDB__CDX);
            checked.entry(".?AVCDX@BGSCombinedCellGeometryDB@@", RE::VTABLE::BGSCombinedCellGeometryDB__CDX);
            checked.type(".?AVPreloadTask@BGSCombinedCellGeometryDB@@", RE::RTTI::BGSCombinedCellGeometryDB__PreloadTask);
            checked.entry(".?AVPreloadTask@BGSCombinedCellGeometryDB@@", RE::VTABLE::BGSCombinedCellGeometryDB__PreloadTask);
            checked.type(".?AVBGSProcedureTreeProcedure@@", RE::RTTI::BGSProcedureTreeProcedure);
            checked.entry(".?AVBGSProcedureTreeProcedure@@", RE::VTABLE::BGSProcedureTreeProcedure);
            checked.type(".?AVBShkbGlobalTransitionData@@", RE::RTTI::BShkbGlobalTransitionData);
            checked.entry(".?AVBShkbGlobalTransitionData@@", RE::VTABLE::BShkbGlobalTransitionData);
            checked.type(".?AUCheckLineOfSightFilterMisc@@", RE::RTTI::CheckLineOfSightFilterMisc);
            checked.entry(".?AUCheckLineOfSightFilterMisc@@", RE::VTABLE::CheckLineOfSightFilterMisc);
            checked.type(".?AVHasSpellVisitor@@", RE::RTTI::HasSpellVisitor);
            checked.entry(".?AVHasSpellVisitor@@", RE::VTABLE::HasSpellVisitor);
            checked.type(".?AVNavMeshSearchMaxCost@@", RE::RTTI::NavMeshSearchMaxCost);
            checked.entry(".?AVNavMeshSearchMaxCost@@", RE::VTABLE::NavMeshSearchMaxCost);
            checked.type(".?AVNavMeshSearchMultipleGoals@@", RE::RTTI::NavMeshSearchMultipleGoals);
            checked.entry(".?AVNavMeshSearchMultipleGoals@@", RE::VTABLE::NavMeshSearchMultipleGoals);
            checked.type(".?AVNavMeshSearchSLPoint@@", RE::RTTI::NavMeshSearchSLPoint);
            checked.entry(".?AVNavMeshSearchSLPoint@@", RE::VTABLE::NavMeshSearchSLPoint);
            checked.type(".?AVStaticAvoidNodeManager@@", RE::RTTI::StaticAvoidNodeManager);
            checked.entry(".?AVStaticAvoidNodeManager@@", RE::VTABLE::StaticAvoidNodeManager);
            checked.type(".?AVUnitTestMemoryHeap@@", RE::RTTI::UnitTestMemoryHeap);
            checked.entry(".?AVUnitTestMemoryHeap@@", RE::VTABLE::UnitTestMemoryHeap);
            checked.type(".?AVhkDefaultBuiltinTypeRegistry@@", RE::RTTI::hkDefaultBuiltinTypeRegistry);
            checked.entry(".?AVhkDefaultBuiltinTypeRegistry@@", RE::VTABLE::hkDefaultBuiltinTypeRegistry);
            checked.type(".?AVhkDefaultClassWrapper@@", RE::RTTI::hkDefaultClassWrapper);
            checked.entry(".?AVhkDefaultClassWrapper@@", RE::VTABLE::hkDefaultClassWrapper);
            checked.type(".?AUVPolygonCollection@hkcdVertexGeometry@@", RE::RTTI::hkcdVertexGeometry__VPolygonCollection);
            checked.entry(".?AUVPolygonCollection@hkcdVertexGeometry@@", RE::VTABLE::hkcdVertexGeometry__VPolygonCollection);
            checked.type(".?AUICollapse@hkgpCgoInternal@@", RE::RTTI::hkgpCgoInternal__ICollapse);
            checked.entry(".?AUICollapse@hkgpCgoInternal@@", RE::VTABLE::hkgpCgoInternal__ICollapse);
            checked.type(".?AUEdgeBarrier@hkgpIndexedMesh@@", RE::RTTI::hkgpIndexedMesh__EdgeBarrier);
            checked.entry(".?AUEdgeBarrier@hkgpIndexedMesh@@", RE::VTABLE::hkgpIndexedMesh__EdgeBarrier);
            checked.type(".?AUIEdgeCollapse@hkgpIndexedMesh@@", RE::RTTI::hkgpIndexedMesh__IEdgeCollapse);
            checked.entry(".?AUIEdgeCollapse@hkgpIndexedMesh@@", RE::VTABLE::hkgpIndexedMesh__IEdgeCollapse);
            checked.type(".?AUITriangleRemoval@hkgpIndexedMesh@@", RE::RTTI::hkgpIndexedMesh__ITriangleRemoval);
            checked.entry(".?AUITriangleRemoval@hkgpIndexedMesh@@", RE::VTABLE::hkgpIndexedMesh__ITriangleRemoval);
            checked.type(".?AUIVertexRemoval@hkgpIndexedMesh@@", RE::RTTI::hkgpIndexedMesh__IVertexRemoval);
            checked.entry(".?AUIVertexRemoval@hkgpIndexedMesh@@", RE::VTABLE::hkgpIndexedMesh__IVertexRemoval);
            checked.type(".?AUExternShape@hkgpMesh@@", RE::RTTI::hkgpMesh__ExternShape);
            checked.entry(".?AUExternShape@hkgpMesh@@", RE::VTABLE::hkgpMesh__ExternShape);
            checked.type(".?AUTriangleShape@hkgpMesh@@", RE::RTTI::hkgpMesh__TriangleShape);
            checked.entry(".?AUTriangleShape@hkgpMesh@@", RE::VTABLE::hkgpMesh__TriangleShape);
            checked.type(".?AVhknpBSShapeCodec@@", RE::RTTI::hknpBSShapeCodec);
            checked.entry(".?AVhknpBSShapeCodec@@", RE::VTABLE::hknpBSShapeCodec);
            checked.type(".?AVQueryCollector@hknpCharacterProxyInternals@@", RE::RTTI::hknpCharacterProxyInternals__QueryCollector);
            checked.entry(".?AVQueryCollector@hknpCharacterProxyInternals@@", RE::VTABLE::hknpCharacterProxyInternals__QueryCollector);
            checked.type(".?AVWorkshopMenuItemLoadTask@nsInventory3DManager@@", RE::RTTI::nsInventory3DManager__WorkshopMenuItemLoadTask);
            checked.entry(".?AVWorkshopMenuItemLoadTask@nsInventory3DManager@@", RE::VTABLE::nsInventory3DManager__WorkshopMenuItemLoadTask);
            checked.type(".?AVAction@BGSMotorAction@@", RE::RTTI::BGSMotorAction__Action);
            checked.entry(".?AVAction@BGSMotorAction@@", RE::VTABLE::BGSMotorAction__Action);
            checked.type(".?AVOptions@@", RE::RTTI::Options);
            checked.entry(".?AVOptions@@", RE::VTABLE::Options);
            checked.type(".?AVSearchPage@@", RE::RTTI::SearchPage);
            checked.entry(".?AVSearchPage@@", RE::VTABLE::SearchPage);
            checked.type(".?AVLoadOrder@@", RE::RTTI::LoadOrder);
            checked.entry(".?AVLoadOrder@@", RE::VTABLE::LoadOrder);
            checked.type(".?AVUI_bar@@", RE::RTTI::UI_bar);
            checked.entry(".?AVUI_bar@@", RE::VTABLE::UI_bar);
            checked.type(".?AVUI_element2@@", RE::RTTI::UI_element2);
            checked.entry(".?AVUI_element2@@", RE::VTABLE::UI_element2);
            checked.type(".?AVUI_bottomBar@@", RE::RTTI::UI_bottomBar);
            checked.entry(".?AVUI_bottomBar@@", RE::VTABLE::UI_bottomBar);
            checked.type(".?AVUI_image@@", RE::RTTI::UI_image);
            checked.entry(".?AVUI_image@@", RE::VTABLE::UI_image);
            checked.type(".?AVMarketplaceContent@@", RE::RTTI::MarketplaceContent);
            checked.entry(".?AVMarketplaceContent@@", RE::VTABLE::MarketplaceContent);
            checked.type(".?AVScrollBar@@", RE::RTTI::ScrollBar);
            checked.entry(".?AVScrollBar@@", RE::VTABLE::ScrollBar);
            checked.type(".?AVLoadOrderEntry@@", RE::RTTI::LoadOrderEntry);
            checked.entry(".?AVLoadOrderEntry@@", RE::VTABLE::LoadOrderEntry);
            checked.type(".?AVUI_tag@@", RE::RTTI::UI_tag);
            checked.entry(".?AVUI_tag@@", RE::VTABLE::UI_tag);
            checked.type(".?AVInterfacedClass@@", RE::RTTI::InterfacedClass);
            checked.entry(".?AVInterfacedClass@@", RE::VTABLE::InterfacedClass);
            checked.type(".?AVUI_ScrollingList@@", RE::RTTI::UI_ScrollingList);
            checked.entry(".?AVUI_ScrollingList@@", RE::VTABLE::UI_ScrollingList);
            checked.type(".?AVUI_homePage@@", RE::RTTI::UI_homePage);
            checked.entry(".?AVUI_homePage@@", RE::VTABLE::UI_homePage);
            checked.type(".?AVUI_Text@@", RE::RTTI::UI_Text);
            checked.entry(".?AVUI_Text@@", RE::VTABLE::UI_Text);
            checked.type(".?AVUI_Button3@@", RE::RTTI::UI_Button3);
            checked.entry(".?AVUI_Button3@@", RE::VTABLE::UI_Button3);
            checked.type(".?AVStorageSpaceBar@@", RE::RTTI::StorageSpaceBar);
            checked.entry(".?AVStorageSpaceBar@@", RE::VTABLE::StorageSpaceBar);
            checked.type(".?AVUI_MarkdownText@@", RE::RTTI::UI_MarkdownText);
            checked.entry(".?AVUI_MarkdownText@@", RE::VTABLE::UI_MarkdownText);
            checked.type(".?AVUI_ScrollingBannerList@@", RE::RTTI::UI_ScrollingBannerList);
            checked.entry(".?AVUI_ScrollingBannerList@@", RE::VTABLE::UI_ScrollingBannerList);
            checked.type(".?AVTagField@@", RE::RTTI::TagField);
            checked.entry(".?AVTagField@@", RE::VTABLE::TagField);
            checked.type(".?AVSideBar@@", RE::RTTI::SideBar);
            checked.entry(".?AVSideBar@@", RE::VTABLE::SideBar);
            checked.type(".?AVArrowScroller@@", RE::RTTI::ArrowScroller);
            checked.entry(".?AVArrowScroller@@", RE::VTABLE::ArrowScroller);
            checked.type(".?AVDownloadProgressBar@@", RE::RTTI::DownloadProgressBar);
            checked.entry(".?AVDownloadProgressBar@@", RE::VTABLE::DownloadProgressBar);
            checked.type(".?AVInfiniteList@@", RE::RTTI::InfiniteList);
            checked.entry(".?AVInfiniteList@@", RE::VTABLE::InfiniteList);
            checked.type(".?AVDescriptionBox@@", RE::RTTI::DescriptionBox);
            checked.entry(".?AVDescriptionBox@@", RE::VTABLE::DescriptionBox);
            checked.type(".?AVGallery_Entry@@", RE::RTTI::Gallery_Entry);
            checked.entry(".?AVGallery_Entry@@", RE::VTABLE::Gallery_Entry);
            checked.type(".?AVUI_Gallery@@", RE::RTTI::UI_Gallery);
            checked.entry(".?AVUI_Gallery@@", RE::VTABLE::UI_Gallery);
            checked.type(".?AVMissingContent@@", RE::RTTI::MissingContent);
            checked.entry(".?AVMissingContent@@", RE::VTABLE::MissingContent);
            checked.type(".?AVLoadOrderBox@@", RE::RTTI::LoadOrderBox);
            checked.entry(".?AVLoadOrderBox@@", RE::VTABLE::LoadOrderBox);
            checked.type(".?AVOfflineLoadOrder@@", RE::RTTI::OfflineLoadOrder);
            checked.entry(".?AVOfflineLoadOrder@@", RE::VTABLE::OfflineLoadOrder);
            checked.type(".?AVDownloadingPopUp@@", RE::RTTI::DownloadingPopUp);
            checked.entry(".?AVDownloadingPopUp@@", RE::VTABLE::DownloadingPopUp);
            checked.type(".?AVUI_topBar@@", RE::RTTI::UI_topBar);
            checked.entry(".?AVUI_topBar@@", RE::VTABLE::UI_topBar);
            checked.type(".?AVLoadOrder_SSB@@", RE::RTTI::LoadOrder_SSB);
            checked.entry(".?AVLoadOrder_SSB@@", RE::VTABLE::LoadOrder_SSB);
            checked.type(".?AVSearchResultsPage@@", RE::RTTI::SearchResultsPage);
            checked.entry(".?AVSearchResultsPage@@", RE::VTABLE::SearchResultsPage);
            checked.type(".?AVLoadOrderArchive@@", RE::RTTI::LoadOrderArchive);
            checked.entry(".?AVLoadOrderArchive@@", RE::VTABLE::LoadOrderArchive);
            checked.type(".?AVFilterSideBar@@", RE::RTTI::FilterSideBar);
            checked.entry(".?AVFilterSideBar@@", RE::VTABLE::FilterSideBar);
            checked.type(".?AVUI_BarButton@@", RE::RTTI::UI_BarButton);
            checked.entry(".?AVUI_BarButton@@", RE::VTABLE::UI_BarButton);
            checked.type(".?AVViewAllEntry@@", RE::RTTI::ViewAllEntry);
            checked.entry(".?AVViewAllEntry@@", RE::VTABLE::ViewAllEntry);
            checked.type(".?AVReloadProgressBar@@", RE::RTTI::ReloadProgressBar);
            checked.entry(".?AVReloadProgressBar@@", RE::VTABLE::ReloadProgressBar);
            checked.type(".?AVScrollBar_Horizontal@@", RE::RTTI::ScrollBar_Horizontal);
            checked.entry(".?AVScrollBar_Horizontal@@", RE::VTABLE::ScrollBar_Horizontal);
            checked.type(".?AVMarketplaceBundleContent@@", RE::RTTI::MarketplaceBundleContent);
            checked.entry(".?AVMarketplaceBundleContent@@", RE::VTABLE::MarketplaceBundleContent);
            checked.type(".?AVMarketplaceContentCollection@@", RE::RTTI::MarketplaceContentCollection);
            checked.entry(".?AVMarketplaceContentCollection@@", RE::VTABLE::MarketplaceContentCollection);
            checked.type(".?AVMarketplaceDataProducer@@", RE::RTTI::MarketplaceDataProducer);
            checked.entry(".?AVMarketplaceDataProducer@@", RE::VTABLE::MarketplaceDataProducer);
            checked.type(".?AVInstalledContent@@", RE::RTTI::InstalledContent);
            checked.entry(".?AVInstalledContent@@", RE::VTABLE::InstalledContent);
            checked.type(".?AVLoadGameDifferentLoadOrderCallBack@@", RE::RTTI::LoadGameDifferentLoadOrderCallBack);
            checked.entry(".?AVLoadGameDifferentLoadOrderCallBack@@", RE::VTABLE::LoadGameDifferentLoadOrderCallBack);
            checked.type(".?AVUI_button2@@", RE::RTTI::UI_button2);
            checked.entry(".?AVUI_button2@@", RE::VTABLE::UI_button2);
            checked.type(".?AVUI_Text2@@", RE::RTTI::UI_Text2);
            checked.entry(".?AVUI_Text2@@", RE::VTABLE::UI_Text2);
            checked.type(".?AVUI_image2@@", RE::RTTI::UI_image2);
            checked.entry(".?AVUI_image2@@", RE::VTABLE::UI_image2);
            checked.type(".?AVUI_bannerEntry@@", RE::RTTI::UI_bannerEntry);
            checked.entry(".?AVUI_bannerEntry@@", RE::VTABLE::UI_bannerEntry);
            checked.type(".?AVLoadOrderEntry_CC@@", RE::RTTI::LoadOrderEntry_CC);
            checked.entry(".?AVLoadOrderEntry_CC@@", RE::VTABLE::LoadOrderEntry_CC);
            checked.type(".?AVallCreationsDownloadedCallback@@", RE::RTTI::allCreationsDownloadedCallback);
            checked.entry(".?AVallCreationsDownloadedCallback@@", RE::VTABLE::allCreationsDownloadedCallback);
            checked.type(".?AVDownloadDataPrompt_Callback@@", RE::RTTI::DownloadDataPrompt_Callback);
            checked.entry(".?AVDownloadDataPrompt_Callback@@", RE::VTABLE::DownloadDataPrompt_Callback);
            checked.type(".?AVImageCreationThread@@", RE::RTTI::ImageCreationThread);
            checked.entry(".?AVImageCreationThread@@", RE::VTABLE::ImageCreationThread);
            checked.type(".?AVdownloadConfirmResetCallback@@", RE::RTTI::downloadConfirmResetCallback);
            checked.entry(".?AVdownloadConfirmResetCallback@@", RE::VTABLE::downloadConfirmResetCallback);
            checked.type(".?AVUI_image3@@", RE::RTTI::UI_image3);
            checked.entry(".?AVUI_image3@@", RE::VTABLE::UI_image3);
            checked.type(".?AVUI_Text3@@", RE::RTTI::UI_Text3);
            checked.entry(".?AVUI_Text3@@", RE::VTABLE::UI_Text3);
            checked.type(".?AVMarketplaceMenu@@", RE::RTTI::MarketplaceMenu);
            checked.entry(".?AVMarketplaceMenu@@", RE::VTABLE::MarketplaceMenu);
            ctx.note("type descriptors", std::to_string(checked.types));
            ctx.note("vtables", std::to_string(checked.vtables));
            ctx.note("no ID on this runtime", std::to_string(checked.withoutId));
            if (!checked.problem.empty()) {
                return Step::fail(checked.problem);
            }
            return Step::pass(std::format("{} type descriptors and {} vtables are their class's, {} have no ID here", checked.types, checked.vtables, checked.withoutId));
        }
    }

    // every RTTI and VTABLE entry of the classes the part declares, through the running game's RTTI
    REBENCH_PROBE("R16b", "classes-vtable-ids", Safety::Safe,
        {
            .kind = Kind::Read,
            .frameBudget = 10,
            .description =
                "Every RE::RTTI and RE::VTABLE entry of the classes r16b's part classes declares: each ID is its class's type descriptor or vtable by RTTI, its parts in order",
        },
        [](Context& ctx) -> Step {
            return checkIds(ctx);
        });
}
