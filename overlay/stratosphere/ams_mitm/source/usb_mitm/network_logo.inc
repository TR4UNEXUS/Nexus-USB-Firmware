    // NS may ask for a Program logo using the native registered path even
    // when the actual Program archive is on SMB or NFS.
    LaunchPin MatchNetworkLogo(ncm::ProgramId title, const char *path, size_t bound, ncm::ContentId *archive) {
        if (!ncm::IsApplicationId(title) || ncm::IsSystemProgramId(title)) return {};
        const auto snapshot = FindLaunchSnapshot(title);
        if (!snapshot || snapshot->network.empty()) return {};
        char canonical[ams::fs::EntryNameLengthMax + 1]{};
        if (std::strncmp(path, "@SdCardContent:/", sizeof("@SdCardContent:/") - 1) != 0 ||
            !verification::Translate(canonical, sizeof(canonical), path, bound)) return {};
        const auto &selection = snapshot->content;
        for (const auto &candidate : {selection.base, selection.patch}) {
            if (candidate == ncm::InvalidContentId) continue;
            char expected[ams::fs::EntryNameLengthMax + 1]{};
            if (R_SUCCEEDED(MakeLaunchContentPath(expected, sizeof(expected), candidate)) &&
                ::strcasecmp(expected, canonical) == 0) {
                *archive = candidate;
                return snapshot;
            }
        }
        return {};
    }

    Result OpenNetworkLogo(std::shared_ptr<ams::fs::fsa::IFileSystem> *out, const LaunchPin &snapshot,
                           const ncm::ContentId &archive, u64 pid) {
        const auto &selection = snapshot->content;
        const bool patch = selection.patch_id != 0 && archive == selection.patch;
        const u64 alternate = patch ? selection.patch_id + (selection.program_id - selection.application_id) : 0;
        std::shared_ptr<fssystem::NcaReader> reader;
        R_TRY(OpenLaunchReader(&reader, *snapshot, archive, "network_logo", pid,
                               fssystem::NcaHeader::ContentType::Program, selection.program_id, alternate));
        const auto section = verification::Select(FsFileSystemType_Logo, static_cast<u8>(reader->GetContentType()));
        R_UNLESS(section.index >= 0 && section.partition && reader->HasFsInfo(section.index),
                 ams::fs::ResultPartitionNotFound());
        fssystem::NcaFsHeaderReader header;
        R_TRY(header.Initialize(*reader, section.index));
        R_UNLESS(header.GetFsType() == fssystem::NcaFsHeader::FsType::PartitionFs,
                 ams::fs::ResultInvalidNcaFileSystemType());
        std::shared_ptr<ams::fs::IStorage> storage;
        std::shared_ptr<fssystem::IAsynchronousAccessSplitter> splitter;
        auto *creators = fssystem::GetFileSystemCreatorInterfaces();
        R_TRY(creators->storage_on_nca_creator->Create(&storage, &splitter, &header, std::move(reader), section.index));
        R_RETURN(creators->partition_fs_creator->Create(out, std::move(storage)));
    }
