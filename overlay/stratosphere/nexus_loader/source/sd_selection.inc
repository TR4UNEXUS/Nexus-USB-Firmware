struct SdNetworkSelection {
    ncm::ContentStorage &storage;
    usb::content::SdLaunchPacket &packet;
    Result Read(bool* found,const ncm::ContentId& id,nexus_sdnet::Member& m){
        *found=false;bool present{};
        R_TRY(storage.Has(&present,id));R_SUCCEED_IF(!present);
        s64 size{};R_TRY(storage.GetSize(&size,id));R_SUCCEED_IF(size!=nexus_sdnet::FileBytes);
        R_TRY(storage.ReadContentIdFile(&m,sizeof(m),id,nexus_sdnet::HeaderBytes));
        *found=nexus_sdnet::Valid(m,id.uuid.data);R_SUCCEED();
    }
    Result Has(bool* found,const ncm::ContentId& id){
        nexus_sdnet::Member m{};R_TRY(Read(found,id,m));R_SUCCEED_IF(!*found);
        for(u32 i=0;i<packet.count;i++)if(!std::memcmp(m.content,packet.members[i].content,16))R_SUCCEED();
        R_UNLESS(packet.count<util::size(packet.members),usb::ResultInvalidParameter());
        packet.members[packet.count++]=m;R_SUCCEED();
    }
};
