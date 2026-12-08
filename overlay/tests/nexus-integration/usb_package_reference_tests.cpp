// SPDX-License-Identifier: GPL-2.0-or-later
#include <stratosphere/usb/usb_package_reference.hpp>
#include <cassert>
#include <vector>
#include <string>
#include <cstdio>

namespace ref = ams::usb::package_ref;
using Bytes = std::vector<std::uint8_t>;
static constexpr char Id[] = "0123456789abcdef0123456789abcdef";

void Put(Bytes &bytes, std::size_t at, std::uint64_t value, unsigned width) {
    for (unsigned i=0; i<width; ++i) bytes.at(at+i)=static_cast<std::uint8_t>(value >> (8*i));
}
Bytes Partition(bool hfs, std::string name, Bytes payload, std::size_t &data_offset) {
    const unsigned stride = hfs ? 64 : 24;
    data_offset = 16+stride+name.size()+1;
    Bytes bytes(data_offset + payload.size());
    std::memcpy(bytes.data(),hfs ? "HFS0" : "PFS0",4);
    Put(bytes,4,1,4);
    Put(bytes,8,name.size()+1,4);
    Put(bytes,24,payload.size(),8);
    std::memcpy(bytes.data()+16+stride,name.c_str(),name.size()+1);
    std::copy(payload.begin(),payload.end(),bytes.begin()+data_offset);
    return bytes;
}
int main() {
    const auto path = std::string("/registered/000000FA/")+Id+".nca";
    ref::Descriptor d{};
    assert(ref::RegisteredId(path.c_str(),d.content_id));
    assert(!ref::RegisteredId(("/other/"+std::string(Id)+".nca").c_str(),d.content_id));
    std::memcpy(d.magic,"NXPKREF1",8);
    std::strcpy(d.path,"/games/library.nsp");
    d.version=1;
    std::size_t off;
    auto pfs = Partition(false,std::string(Id)+".cnmt.nca",Bytes(4096),off);
    d.size=4096; d.package_size=pfs.size(); d.offset=off;
    auto valid = [&](const Bytes &b) {
        return ref::ValidateContainer(d,[&](std::uint64_t at,void *out,std::size_t n) {
            assert(at<=b.size() && n<=b.size()-at);
            std::memcpy(out,b.data()+at,n);
            return true;
        });
    };
    assert(ref::ValidDescriptor(d,d.content_id) && valid(pfs));
    ++d.offset; assert(!valid(pfs)); --d.offset;
    auto corrupt=pfs;
    Put(corrupt,16,UINT64_MAX,8); assert(!valid(corrupt));
    corrupt=pfs; Put(corrupt,32,52,4); assert(!valid(corrupt));
    corrupt=pfs; Put(corrupt,4,UINT32_MAX,4); assert(!valid(corrupt));
    corrupt=pfs; corrupt[40]='f'; assert(!valid(corrupt));
    corrupt=pfs; corrupt[off-1]='x'; assert(!valid(corrupt));
    for (const char *bad : {"/games/../hidden.nsp","/games/.. /hidden.nsp","/games//bad.nsp","boot:/bad.nsp",
                            "/a\\b.nsp","/a/\"dir/b.nsp","/a/real.nca","/a.bin"}) {
        assert(!ref::SafePackagePath(bad,std::strlen(bad)));
    }
    assert(ref::SafePackagePath("/games/test.NSZ",15));
    std::uint8_t wrong[16]{};
    assert(!ref::ValidDescriptor(d,wrong));
    auto secure = Partition(true,std::string(Id)+".nca",Bytes(4096),off);
    std::size_t root_header;
    auto root=Partition(true,"secure",secure,root_header);
    constexpr auto start=0x400;
    Bytes xci(start+root.size());
    std::copy(root.begin(),root.end(),xci.begin()+start);
    std::memcpy(xci.data()+0x100,"HEAD",4);
    Put(xci,0x130,start,8); Put(xci,0x138,root_header,8);
    std::strcpy(d.path,"/games/game.XCI");d.package_size=xci.size();d.offset=start+root_header+off;
    assert(valid(xci));
    corrupt=xci;Put(corrupt,start+24,secure.size()-1,8); assert(!valid(corrupt));
    corrupt=xci;corrupt[start+80]='f'; assert(!valid(corrupt));
    corrupt=xci;Put(corrupt,0x138,1,8);assert(!valid(corrupt));
    Bytes prefixed(0x1000);
    prefixed.insert(prefixed.end(),xci.begin(),xci.end());
    d.offset+=0x1000;d.package_size=prefixed.size();assert(valid(prefixed));
    // A sector-aligned cartridge with complete payloads and one absent padding sector.
    auto member=Partition(true,std::string(Id)+".cnmt.nca",{},off);
    member.resize(4096);
    const auto length=member.size()-off;
    Put(member,24,length,8);
    auto outer=Partition(true,"secure",{},root_header);
    outer.resize(512);
    Put(outer,8,512-80,4);
    Put(outer,24,member.size()+512,8);
    Bytes trimmed(start);
    std::memcpy(trimmed.data()+0x100,"HEAD",4);
    Put(trimmed,0x130,start,8);Put(trimmed,0x138,outer.size(),8);
    trimmed.insert(trimmed.end(),outer.begin(),outer.end());
    trimmed.insert(trimmed.end(),member.begin(),member.end());
    Put(trimmed,0x118,trimmed.size()/512-1,8);
    d.offset=start+512+off;d.size=length;d.package_size=trimmed.size();
    assert(ref::ValidDescriptor(d,d.content_id) && valid(trimmed));
    // Another game's content ID follows exactly the same lookup, even with a new name.
    auto other_game=trimmed;
    auto first_id_byte=d.content_id[0];
    d.content_id[0]=0xfe;
    other_game[start+512+80]='f';other_game[start+512+81]='e';
    std::strcpy(d.path,"/Games/Another game/new name.xci");
    assert(ref::ValidDescriptor(d,d.content_id) && valid(other_game));
    assert(!valid(trimmed));
    d.content_id[0]=first_id_byte;
    corrupt=trimmed;Put(corrupt,0x118,0,8);assert(!valid(corrupt));
    corrupt=trimmed;Put(corrupt,start+24,member.size()+1024,8);assert(!valid(corrupt));
    corrupt=trimmed;corrupt[start+80]='x';assert(!valid(corrupt));
    corrupt=trimmed;Put(corrupt,start+512+24,length+1,8);++d.size;assert(!valid(corrupt));--d.size;
    corrupt=trimmed;corrupt.pop_back();--d.package_size;assert(!valid(corrupt));++d.package_size;
    std::strcpy(d.path,"/games/game.xcz");assert(!valid(trimmed));
    std::strcpy(d.path,"/games/game.xci");
    Bytes cert(0x1000);
    cert.insert(cert.end(),trimmed.begin(),trimmed.end());
    d.offset+=0x1000;d.package_size=cert.size();assert(valid(cert));
    std::puts("Package references verified: ordinary NSP, CNMT, XCI secure partition, bounds, media path, wrong member, and malformed headers");
}
