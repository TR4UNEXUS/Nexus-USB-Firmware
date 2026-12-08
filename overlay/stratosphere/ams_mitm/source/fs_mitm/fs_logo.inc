        if (filesystem_type == FsFileSystemType_Logo && attributes == ams::fs::ContentAttributes_None &&
            m_client_info.program_id == ncm::SystemProgramId::Ns) {
            ncm::ContentId archive{};
            const auto network = usb_storage::MatchNetworkLogo(program_id, path.str, sizeof(path.str), &archive);
            if (network) {
                const auto trace = [&](Result rc, const char *message) {
                    usb_storage::RecordLaunchBoundaryTrace(usb_storage::FsAmOpenFileSystemWithId, program_id,
                        static_cast<u8>(filesystem_type), rc, message);
                };
                FsFileSystem native{};
                const Result stock = fsOpenFileSystemWithIdAndAttributesFwd(m_forward_service.get(), &native,
                    raw_program_id, filesystem_type, path.str, static_cast<u8>(attributes));
                trace(stock, "Network logo: native SD mount");
                if (R_SUCCEEDED(stock)) {
                    const sf::cmif::DomainObjectId id{serviceGetObjectId(&native.s)};
                    auto fs = MakeSharedFileSystem(std::make_shared<fs::RemoteFileSystem>(native), false);
                    R_UNLESS(fs != nullptr, ams::fs::ResultAllocationMemoryFailed());
                    out.SetValue(std::move(fs), id);
                    R_SUCCEED();
                }
                // An SD link contains the NCA header but ends before the logo
                // section. Only location/extent errors can select the network path.
                const bool missing = ams::fs::ResultPathNotFound::Includes(stock) ||
                    ams::fs::ResultOutOfRange::Includes(stock) ||
                    ams::fs::ResultNcaBaseStorageOutOfRangeA::Includes(stock) ||
                    ams::fs::ResultNcaBaseStorageOutOfRangeB::Includes(stock) ||
                    ams::fs::ResultNcaBaseStorageOutOfRangeC::Includes(stock) ||
                    ams::fs::ResultNcaBaseStorageOutOfRangeD::Includes(stock) ||
                    ams::fs::ResultNcaBaseStorageOutOfRangeE::Includes(stock);
                R_UNLESS(missing, stock);
                const Result routed = [&]() -> Result {
                    std::shared_ptr<ams::fs::fsa::IFileSystem> base, domain;
                    R_TRY(usb_storage::OpenNetworkLogo(&base, network, archive, m_client_info.process_id.value));
                    sf::cmif::DomainObjectId id{};
                    R_TRY(WrapUsbProgramFileSystemForMitm(&domain, &id, std::move(base), m_forward_service, program_id));
                    auto fs = MakeSharedFileSystem(std::move(domain), false, true);
                    R_UNLESS(fs != nullptr, ams::fs::ResultAllocationMemoryFailed());
                    out.SetValue(std::move(fs), id);
                    R_SUCCEED();
                }();
                trace(routed, "Network logo: archive mount and publish");
                R_RETURN(routed);
            }
        }
