// SPDX-License-Identifier: GPL-3.0-or-later
#include <switch.h>
#include <dirent.h>
#include <cstdio>
#include <map>
#include <array>
#include <smb2/smb2-errors.h>
#include <minIni.h>
#include "ipc_server.h"
#include "remote.hpp"
#include "lan_request.hpp"

using namespace netplay;
namespace {
constexpr Result Invalid=MAKERESULT(Module_Libnx,LibnxError_BadInput);
constexpr Result Missing=MAKERESULT(Module_Libnx,LibnxError_NotFound);
constexpr Result Io=MAKERESULT(Module_Libnx,LibnxError_IoError);
constexpr char Settings[]="sdmc:/config/nexusmanager/network.ini";
struct Saved { Route route; std::string password; };
std::map<std::string,Saved> routes;
struct OpenPackage {
    Remote remote;
    std::string key;
    uint64_t last_used{}, start{};
    size_t cached{};
    alignas(4096) unsigned char data[Chunk];
    void Reset() { key.clear(); cached=0; remote.Close(); }
};
// Games routinely alternate between their base and update archives.
OpenPackage open_packages[2];
uint64_t use_counter{};
OpenPackage& SelectPackage(const std::string& key) {
    for(auto& slot:open_packages)if(slot.key==key)return slot;
    for(auto& slot:open_packages)if(slot.key.empty())return slot;
    return open_packages[0].last_used<=open_packages[1].last_used?open_packages[0]:open_packages[1];
}
bool sockets{};
LanRequest lan;
uint64_t last_network_read{};
constexpr uint64_t NetworkIdleNs=60'000'000'000ULL;

uint64_t NowNs() { return armTicksToNs(armGetSystemTick()); }
void ReleaseNetwork() {
    lan.Close();
    last_network_read=0;
}

constexpr unsigned ReconnectDelayMs[] = {250, 750, 1500};
constexpr unsigned MaxAttempts = 1 + std::size(ReconnectDelayMs);
struct ReadEvent {
    const char* stage{};
    const char* source{};
    int detail{};
    LanStatus lan_status{};
    unsigned attempt{};
    uint32_t smb_status{};
    uint64_t uptime_ms{};
    uint64_t offset{};
    size_t bytes{};
};
std::array<ReadEvent, 24> pending{};
size_t event_count{};
unsigned failures_written{}, opens_written{};
void RememberEvent(const ReadEvent& event) {
    if (event_count == pending.size()) return;
    pending[event_count] = event;
    pending[event_count++].uptime_ms = NowNs()/1'000'000;
}
void WriteReadEvents() {
    constexpr char path[] = "sdmc:/atmosphere/logs/nexus_netplay_read.txt";
    constexpr char previous[] = "sdmc:/atmosphere/logs/nexus_netplay_read.previous.txt";
    if (!event_count) return;
    struct stat info{};
    if (stat(path, &info) == 0 && info.st_size >= 32 * 1024) {
        std::remove(previous);
        if (std::rename(path, previous) != 0) {
            event_count = 0;
            return;
        }
    }
    if (auto f = std::fopen(path, "ab")) {
        for (size_t i=0; i<event_count; ++i) {
            const auto &event=pending[i];
            std::fprintf(f, "uptime_ms=%llu source=%s stage=%s detail=%d network=0x%08X state=%d lan_ip=%d wait_ms=%u attempt=%u smb_status=0x%08X offset=%llu bytes=%zu\n",
                static_cast<unsigned long long>(event.uptime_ms), event.source,event.stage,event.detail,
                event.lan_status.result,event.lan_status.state,event.lan_status.address,event.lan_status.waited_ms,
                event.attempt,event.smb_status,static_cast<unsigned long long>(event.offset),event.bytes);
        }
        std::fclose(f);
    }
    event_count = 0;
}

bool CanReconnect(const ReadEvent& event) {
    if (event.detail == -EACCES || event.detail == -EPERM || event.detail == -ENOENT) return false;
    switch (event.smb_status) {
        case SMB2_STATUS_ACCESS_DENIED:
        case SMB2_STATUS_LOGON_FAILURE:
        case SMB2_STATUS_PASSWORD_EXPIRED:
        case SMB2_STATUS_ACCOUNT_DISABLED:
        case SMB2_STATUS_BAD_NETWORK_NAME:
        case SMB2_STATUS_OBJECT_NAME_NOT_FOUND:
            return false;
    }
    return std::strcmp(event.stage,"smb-connect")==0 || std::strcmp(event.stage,"smb-read")==0 ||
           std::strcmp(event.stage,"nfs-mount")==0 || std::strcmp(event.stage,"nfs-read")==0;
}

std::string Setting(const Route& r,const char* key) {
    char text[600]{};
    ini_gets(r.profile,key,"",text,sizeof(text),Settings);
    return text;
}
bool Login(const Route& r,std::string& password) {
    password.clear();
    if(r.nfs)return true;
    if(Setting(r,"protocol")!="SMB" || Setting(r,"host")!=r.host || Setting(r,"user")!=r.user ||
       Setting(r,"domain")!=r.domain || Setting(r,"share")!=r.share)return false;
    if(!r.user[0])return true;
    if(Setting(r,"remember_password")!="1" || Setting(r,"password_saved")!="1" ||
       Setting(r,"password_protocol")!="SMB" || Setting(r,"password_host")!=r.host ||
       Setting(r,"password_domain")!=r.domain || Setting(r,"password_user")!=r.user ||
       Setting(r,"password_share")!=r.share)return false;
    const auto s=Setting(r,"password_hex_0")+Setting(r,"password_hex_1");
    if(s.size()>1024 || s.size()%2)return false;
    auto digit=[](char c){return c>='0'&&c<='9'?c-'0':c>='a'&&c<='f'?10+c-'a':-1;};
    for(size_t i=0;i<s.size();i+=2) {
        int a=digit(s[i]),b=digit(s[i+1]);
        if(a<0 || b<0 || !(a||b))return false;
        password.push_back(static_cast<char>(16*a+b));
    }
    return true;
}
bool Load(const std::string& key) {
    if(!Key(key))return false;
    for(auto& slot:open_packages)if(slot.key==key)slot.Reset();
    routes.erase(key);
    if(routes.size()>=512)return false;
    auto f=std::fopen((std::string(Directory)+"/"+key+".link").c_str(),"rb");
    if(!f)return false;
    Saved s{};
    bool ok=std::fread(&s.route,1,sizeof(Route),f)==sizeof(Route) && std::fgetc(f)==EOF && !std::ferror(f);
    std::fclose(f);
    unsigned char hash[32];
    sha256CalculateHash(hash,&s.route,sizeof(Route));
    if(!ok || key!=Hex(hash) || !Sane(s.route) || !Login(s.route,s.password))return false;
    routes.emplace(key,std::move(s));
    return true;
}
bool Connect(OpenPackage& slot,const std::string& key,const Saved& s,bool retry,ReadEvent& error) {
    slot.last_used=++use_counter;
    if(key==slot.key)return true;
    slot.Reset();
    auto& remote=slot.remote;
    if(!OnSd(s.route))error.lan_status=lan.Acquire(retry);
    if(!OnSd(s.route) && !sockets) {
        auto cfg=*socketGetDefaultInitConfig();
        cfg.tcp_tx_buf_size=32768;cfg.tcp_tx_buf_max_size=32768;
        cfg.tcp_rx_buf_size=131072;cfg.tcp_rx_buf_max_size=131072;
        cfg.sb_efficiency=2;cfg.num_bsd_sessions=1;
        const Result rc=socketInitialize(&cfg);
        if(R_FAILED(rc)){error.stage="socket-init";error.detail=static_cast<int>(rc);return false;}
        sockets=true;
    }
    Sha256Context sha;sha256ContextCreate(&sha);
    auto add=[&](const void* data,size_t size){sha256ContextUpdate(&sha,data,size);};
    if(!remote.Open(s.route,s.password.c_str()) ||
       !Fingerprint(s.route.size,[&](auto at,auto data,auto size){return remote.Read(at,data,size);},add)){
        error.stage=remote.Stage();error.detail=remote.Detail();error.smb_status=remote.SmbStatus();slot.Reset();return false;
    }
    unsigned char digest[32];sha256ContextGetHash(&sha,digest);
    if(std::memcmp(digest,s.route.fingerprint,32)){error.stage="package-fingerprint";slot.Reset();return false;}
    slot.key=key;return true;
}
bool ReadAt(OpenPackage& slot,uint64_t off,unsigned char* dest,size_t size,uint64_t total) {
    if(slot.cached && off>=slot.start && off-slot.start<=slot.cached && size<=slot.cached-(off-slot.start)) {
        std::memcpy(dest,slot.data+(off-slot.start),size);return true;
    }
    slot.cached=0;
    const auto n=static_cast<size_t>(std::min<uint64_t>(Chunk,total-off));
    // A failed speculative read must not fail a smaller request that can be served.
    if(!slot.remote.Read(off,slot.data,n))return n>size && slot.remote.Read(off,dest,size);
    slot.start=off;slot.cached=n;
    std::memcpy(dest,slot.data,size);return true;
}
Result Dispatch(void*,const SwitubeIpcServerRequest* req,uint8_t* output,size_t* size) {
    const auto cmd=req->command_id;
    if(cmd>2 || !req->data || req->data_size<(cmd==1?sizeof(Request):32) ||
       req->hipc.meta.num_recv_buffers!=(cmd==1?1u:0u) || req->hipc.meta.num_send_buffers)return Invalid;
    // IPC to other services reuses TLS. Copy the input AND the descriptor first.
    Request in{};std::memcpy(&in,req->data,cmd==1?sizeof(in):32);
    size_t requested=0;unsigned char* dest=nullptr;
    if(cmd==1){
        auto desc=req->hipc.data.recv_buffers[0];
        requested=hipcGetBufferSize(&desc);dest=static_cast<unsigned char*>(hipcGetBufferAddress(&desc));
        if(!dest || requested>Chunk)return Invalid;
    }
    const auto key=Hex(in.id);
    if(cmd==2)return Load(key)?0:Missing;
    const auto it=routes.find(key);
    if(it==routes.end())return Missing;
    const auto& s=it->second;
    uint64_t result=s.route.size;
    if(cmd==1) {
        if(in.offset>result)return Invalid;
        result=std::min<uint64_t>(requested,result-in.offset);
        auto& slot=SelectPackage(key);
        const uint64_t start = NowNs();
        for(unsigned attempt=0;result && attempt<MaxAttempts;++attempt) {
            ReadEvent error{};
            error.source=OnSd(s.route)?"SD":s.route.nfs?"NFS":"SMB";
            error.offset=in.offset;error.bytes=result;error.attempt=attempt+1;
            const bool opening=slot.key!=key;
            if(!OnSd(s.route))last_network_read=NowNs();
            if(Connect(slot,key,s,attempt!=0,error)) {
                if(ReadAt(slot,in.offset,dest,result,s.route.size)){
                    if(opening && !OnSd(s.route) && opens_written<12){
                        error.stage="first-read-ok";RememberEvent(error);++opens_written;
                    }
                    break;
                }
                error.stage=slot.remote.Stage();error.detail=slot.remote.Detail();
                error.smb_status=slot.remote.SmbStatus();
            }
            slot.Reset();
            if(failures_written<48){RememberEvent(error);++failures_written;}
            if(attempt+1==MaxAttempts)return Io;
            // Keep the original single retry on read/open errors. Only
            // transient LAN failures get a longer window when attempts return quickly.
            if(attempt && (OnSd(s.route) || !CanReconnect(error)))return Io;
            if(!OnSd(s.route)) {
                const uint64_t delay=ReconnectDelayMs[attempt]*1'000'000ULL;
                if(attempt && NowNs()-start+delay>=5'000'000'000ULL)return Io;
                svcSleepThread(delay);
            }
        }
    }
    std::memcpy(output,&result,sizeof(result));*size=sizeof(result);return 0;
}
}
extern "C" {
void __libnx_init_time(void);
u32 __nx_applet_type=AppletType_None;
u32 __nx_fs_num_sessions=1;
void __libnx_initheap() {
    alignas(4096) static char heap[5*1024*1024];
    extern char *fake_heap_start,*fake_heap_end;
    fake_heap_start=heap;fake_heap_end=heap+sizeof(heap);
}
void __appInit() {
    if(R_FAILED(smInitialize()))return;
    if(R_SUCCEEDED(setsysInitialize())){
        SetSysFirmwareVersion v{};
        if(R_SUCCEEDED(setsysGetFirmwareVersion(&v)))hosversionSet(MAKEHOSVERSION(v.major,v.minor,v.micro));
        setsysExit();
    }
    if(R_SUCCEEDED(fsInitialize()))fsdevMountSdmc();
    if(R_SUCCEEDED(timeInitialize()))__libnx_init_time();
}
void __appExit(){ReleaseNetwork();if(sockets)socketExit();fsdevUnmountAll();fsExit();timeExit();smExit();}
}
int main() {
    if(auto d=opendir(Directory)) {
        while(auto e=readdir(d)){
            std::string_view name(e->d_name);
            if(name.size()==69 && name.substr(64)==".link")Load(std::string(name.substr(0,64)));
        }
        closedir(d);
    }
    SwitubeIpcServer server{};
    if(R_FAILED(switubeIpcServerInitialize(&server,"nx:nplay",4)))return 1;
    for(;;) {
        uint64_t timeout=UINT64_MAX;
        if(last_network_read) {
            const auto idle=NowNs()-last_network_read;
            if(idle>=NetworkIdleNs){
                for(auto& slot:open_packages) {
                    const auto it=routes.find(slot.key);
                    if(it!=routes.end() && !OnSd(it->second.route))slot.Reset();
                }
                ReleaseNetwork();
            }else timeout=NetworkIdleNs-idle;
        }
        // Only write diagnostics after a quiet interval between IPC calls.
        // Reading the next archive block can require this service again.
        if(event_count)timeout=std::min<uint64_t>(timeout,500'000'000);
        const Result rc=switubeIpcServerProcess(&server,Dispatch,nullptr,timeout);
        if(rc==KERNELRESULT(TimedOut) && event_count)WriteReadEvents();
    }
}
