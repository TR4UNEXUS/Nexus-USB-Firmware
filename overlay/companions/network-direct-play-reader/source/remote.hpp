// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "route.hpp"
#include <algorithm>
#include <cerrno>
#include <fcntl.h>
#include <cstdio>
#include <sys/stat.h>
#include <unistd.h>
#include <time.h>
#include <smb2/smb2.h>
#include <smb2/libsmb2.h>
#include <libnfs.h>

namespace netplay {
class Remote {
    smb2_context *smb{};
    smb2fh *sf{};
    nfs_context *nfs{};
    nfsfh *nf{};
    int sd{-1};
    size_t limit{};
    const char* stage{"idle"};
    int detail{};
    bool Fail(int code) { detail=code;return false; }
public:
    const char* Stage() const { return stage; }
    int Detail() const { return detail; }
    uint32_t SmbStatus() const { return smb ? static_cast<uint32_t>(smb2_get_nterror(smb)) : 0; }
    Remote()=default;
    Remote(const Remote&)=delete;
    ~Remote(){Close();}
    void Close() {
        // Destroying the context closes its socket and releases file handles.
        if(smb){smb2_destroy_context(smb);smb=nullptr;sf=nullptr;}
        if(nfs){if(nf)nfs_close(nfs,nf);nfs_destroy_context(nfs);nfs=nullptr;nf=nullptr;}
        if(sd>=0){close(sd);sd=-1;}
        limit=0;
    }
    bool Open(const Route& r,const char* password) {
        Close();
        stage="route";detail=0;
        if(!Sane(r))return false;
        if(OnSd(r)){
            stage="sd-open";
            sd=open((std::string("sdmc:")+r.path).c_str(),O_RDONLY);
            struct stat st{};
            if(sd<0 || fstat(sd,&st))return Fail(errno);
            stage="package-size";
            return S_ISREG(st.st_mode) && st.st_size>=0 && uint64_t(st.st_size)==r.size;
        }
        if(r.nfs) {
            stage="nfs-init";
            nfs=nfs_init_context();
            if(!nfs)return false;
            nfs_set_timeout(nfs,2500);
            nfs_set_autoreconnect(nfs,0);
            nfs_set_retrans(nfs,0);
            nfs_set_readonly(nfs,1);
            // libnfs negotiates v3, then v4.0 when no version is pinned.
            stage="nfs-mount";
            int rc=nfs_mount(nfs,r.host,r.share);
            if(rc)return Fail(rc);
            stage="nfs-open";
            rc=nfs_open(nfs,r.path,O_RDONLY,&nf);
            if(rc)return Fail(rc);
            nfs_stat_64 st{};
            stage="nfs-stat";
            rc=nfs_fstat64(nfs,nf,&st);
            if(rc)return Fail(rc);
            stage="package-size";
            if(st.nfs_size!=r.size)return false;
            limit=nfs_get_readmax(nfs);
        } else {
            const bool guest=!r.user[0] && !password[0];
            const std::string share=std::string(r.share).substr(0,std::string_view(r.share).find('/'));
            for(unsigned attempt=0;attempt<(guest?2u:1u);++attempt) {
                Close();
                stage="smb-init";
                smb=smb2_init_context();
                if(!smb)return false;
                smb2_set_version(smb,SMB2_VERSION_ANY);
                smb2_set_timeout(smb,3);
                smb2_set_security_mode(smb,SMB2_NEGOTIATE_SIGNING_ENABLED);
                const char* user=guest?(attempt?"Guest":""):r.user;
                smb2_set_user(smb,user);
                smb2_set_domain(smb,r.domain);
                smb2_set_password(smb,guest&&!attempt?nullptr:password);
                stage="smb-connect";
                const int rc=smb2_connect_share(smb,r.host,share.c_str(),nullptr);
                if(!rc)break;
                if(!guest || attempt)return Fail(rc);
            }
            stage="smb-open";
            sf=smb2_open(smb,r.path+1,O_RDONLY);
            smb2_stat_64 st{};
            if(!sf)return Fail(smb2_get_nterror(smb));
            stage="smb-stat";
            const int rc=smb2_fstat(smb,sf,&st);
            if(rc)return Fail(rc);
            stage="package-size";
            if(st.smb2_size!=r.size)return false;
            limit=smb2_get_max_read_size(smb);
        }
        stage="read-limit";
        return limit!=0;
    }
    bool Read(uint64_t at,void* dest,size_t bytes) {
        stage=sd>=0?"sd-read":smb?"smb-read":"nfs-read";detail=0;
        auto *p=static_cast<uint8_t*>(dest);
        if(sd>=0){
            if(at>INT64_MAX || lseek(sd,static_cast<off_t>(at),SEEK_SET)!=static_cast<off_t>(at))return false;
            while(bytes){
                const auto got=read(sd,p,bytes);
                if(got<=0)return false;
                p+=got;bytes-=size_t(got);
            }
            return true;
        }
        while(bytes && limit) {
            const auto n=std::min({bytes,limit,size_t(Chunk)});
            const int got=smb?smb2_pread(smb,sf,p,n,at):nfs_pread(nfs,nf,p,n,at);
            if(got<=0 || size_t(got)>n)return Fail(got);
            at+=got;p+=got;bytes-=got;
        }
        return bytes==0;
    }
};
}
