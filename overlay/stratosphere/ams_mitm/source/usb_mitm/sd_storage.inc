// Included in usb_mitm's anonymous namespace.
class NetworkMemberStorage final : public ams::fs::IStorage {
    nexus_sdnet::Member member;
public:
    explicit NetworkMemberStorage(const nexus_sdnet::Member& m):member(m){}
    Result Read(s64 at,void* dst,size_t size) override {
        R_UNLESS(at>=0 && static_cast<u64>(at)<=member.size && size<=member.size-static_cast<u64>(at)
            && (dst || !size),ams::fs::ResultInvalidArgument());
        R_SUCCEED_IF(size==0);
        ::Service svc{};
        R_TRY(::smGetService(&svc,"nx:nplay"));
        ON_SCOPE_EXIT {::serviceClose(&svc);};
        // Caller memory can belong to a different IPC session. Use pages owned by this module.
        static os::SdkMutex mutex;
        alignas(0x1000) static u8 bounce[128_KB];
        struct {u8 route[32];u64 offset;} req{};
        std::memcpy(req.route,member.route,32);
        std::scoped_lock lock(mutex);
        for(size_t done=0;done<size;){
            const auto n=std::min(sizeof(bounce),size-done);u64 got{};
            req.offset=member.offset+static_cast<u64>(at)+done;
            R_TRY(serviceDispatchInOut(&svc,1,req,got,.buffer_attrs={SfBufferAttr_HipcMapAlias|SfBufferAttr_Out},.buffers={{bounce,n}}));
            R_UNLESS(got==n,ams::fs::ResultOutOfRange());
            std::memcpy(static_cast<u8*>(dst)+done,bounce,n);done+=n;
        }
        R_SUCCEED();
    }
    Result GetSize(s64* out) override { *out=static_cast<s64>(member.size);R_SUCCEED(); }
    Result Flush() override {R_SUCCEED();}
    Result Write(s64,const void*,size_t) override {R_THROW(ams::fs::ResultUnsupportedOperation());}
    Result SetSize(s64) override {R_THROW(ams::fs::ResultUnsupportedOperation());}
    Result OperateRange(void* dst,size_t len,ams::fs::OperationId op,s64,s64,const void*,size_t) override {
        if(op==ams::fs::OperationId::Invalidate)R_SUCCEED();
        if(op==ams::fs::OperationId::QueryRange && dst && len==sizeof(ams::fs::QueryRangeInfo)){
            static_cast<ams::fs::QueryRangeInfo*>(dst)->Clear();R_SUCCEED();
        }
        R_THROW(ams::fs::ResultUnsupportedOperation());
    }
};
