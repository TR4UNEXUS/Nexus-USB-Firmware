// Separate test build. Calls are made only for a complete Nexus network alias.
namespace {
    // IFile::Read supplies an OutNonSecureBuffer. Horizon cannot map that
    // borrowed buffer into the reader as a normal IPC buffer. Transfer into
    // pages owned by ams_mitm first, then copy into the filesystem caller.
    constinit os::SdkMutex g_network_buffer_mutex;
    alignas(0x1000) u8 g_network_read_buffer[128_KB];
    bool NetworkKey(const char *path, u8 (&id)[32]) {
        constexpr char prefix[]="/.nexus-netplay/";
        if (std::strncmp(path,prefix,sizeof(prefix)-1)!=0) return false;
        const char *hex=path+sizeof(prefix)-1;
        if (std::strlen(hex)!=68 || (std::strcmp(hex+64,".nsp") && std::strcmp(hex+64,".xci"))) return false;
        for(size_t i=0;i<32;++i) {
            const int a=package_ref::Hex(hex[2*i]), b=package_ref::Hex(hex[2*i+1]);
            if(a<0 || b<0)return false;
            id[i]=static_cast<u8>(a*16+b);
        }
        return true;
    }
    Result OpenNetworkReader(::Service *out) {
        bool available{};
        R_UNLESS(R_SUCCEEDED(sm::HasService(&available,sm::ServiceName::Encode("nx:nplay"))) && available &&
                 R_SUCCEEDED(::smGetService(out,"nx:nplay")),usb::ResultResourceBusy());
        R_SUCCEED();
    }
    Result NetworkInfo(const u8 (&id)[32], volume::FileInfo *out) {
        ::Service reader{};
        R_TRY(OpenNetworkReader(&reader));
        ON_SCOPE_EXIT { ::serviceClose(&reader); };
        u64 size{};
        const auto rc=serviceDispatchInOut(&reader,0,id,size);
        R_UNLESS(R_SUCCEEDED(rc) && size && size<=INT64_MAX,usb::ResultFileNotFound());
        *out={};out->size=size;
        R_SUCCEED();
    }
    Result NetworkRead(const u8 (&id)[32], u64 at,void *buffer,size_t size,size_t *out) {
        *out=0;
        R_SUCCEED_IF(!size);
        ::Service reader{};
        R_TRY(OpenNetworkReader(&reader));
        ON_SCOPE_EXIT { ::serviceClose(&reader); };
        struct { u8 id[32]; u64 offset; } request{};
        std::memcpy(request.id,id,sizeof(id));
        while(*out<size) {
            const auto n=std::min<size_t>(size-*out,sizeof(g_network_read_buffer));
            R_UNLESS(at<=UINT64_MAX-*out,usb::ResultInvalidParameter());
            request.offset=at+*out;
            std::scoped_lock buffer_lock(g_network_buffer_mutex);
            u64 got{};
            const auto rc=serviceDispatchInOut(&reader,1,request,got,
                .buffer_attrs={SfBufferAttr_HipcMapAlias | SfBufferAttr_Out},
                .buffers={{g_network_read_buffer,n}});
            R_UNLESS(R_SUCCEEDED(rc) && got<=n,usb::ResultResourceBusy());
            std::memcpy(static_cast<u8*>(buffer)+*out,g_network_read_buffer,static_cast<size_t>(got));
            *out+=static_cast<size_t>(got);
            if(got<n)break;
        }
        R_SUCCEED();
    }
}
