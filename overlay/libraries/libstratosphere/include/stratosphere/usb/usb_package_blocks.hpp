// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <stratosphere/usb/usb_package_reference.hpp>
#include <memory>
#include <new>

namespace ams::usb::package_blocks {
    using Byte = std::uint8_t;
    using Size = std::uint64_t;
    inline constexpr Size Prefix = 0x4000;
    inline constexpr unsigned MaxShift = 20;
    inline constexpr unsigned Group = 128;
    inline constexpr unsigned BlockCapability = 4;

    struct Section {
        Size start, end;
        unsigned mode;
        Byte key[16], nonce[16];
    };

    enum class Outcome { Ok, Invalid, NoMemory };

    class Scratch {
        unsigned capacity{};
        std::unique_ptr<Byte[]> encoded, plain;
        const void *owner{};
        unsigned last_block{};
    public:
        void Invalidate() { owner = nullptr; }
        bool Reserve(unsigned bytes) {
            if (capacity >= bytes) return true;
            owner = nullptr;
            encoded.reset(); plain.reset(); capacity = 0;
            encoded.reset(new (std::nothrow) Byte[bytes]);
            plain.reset(new (std::nothrow) Byte[bytes]);
            if (!encoded || !plain) { encoded.reset(); plain.reset(); return false; }
            capacity=bytes;
            return true;
        }
        friend class Index;
    };

    class Index {
        Size member{}, stored{}, logical{}, table{}, payload{};
        unsigned shift{}, blocks{}, sections_count{};
        std::unique_ptr<Section[]> sections;
        std::unique_ptr<Size[]> anchors;

        static void Erase(void *p, size_t n) {
            auto *out = static_cast<volatile Byte *>(p);
            for (size_t i=0; i<n; ++i) out[i]=0;
        }

    public:
        Index() = default;
        Index(const Index &) = delete;
        ~Index() {
            if (sections) Erase(sections.get(), sizeof(Section)*sections_count);
        }

        template<class Read>
        Outcome Open(Size at, Size packed, Size size, Read &read) {
            // The parent validates membership and at+packed against the container.
            if (packed < Prefix+16 || size <= Prefix || at > UINT64_MAX-packed || sections) return Outcome::Invalid;
            member=at; stored=packed; logical=size;
            Byte header[24];
            if (!read(at+Prefix, header, 16) || std::memcmp(header,"NCZSECTN",8)) return Outcome::Invalid;
            const Size count = package_ref::Little(header+8,8);
            if (!count || count>64 || count*64 > packed-Prefix-16) return Outcome::Invalid;
            sections_count=static_cast<unsigned>(count);
            sections.reset(new (std::nothrow) Section[sections_count]{});
            if (!sections) return Outcome::NoMemory;
            Size previous=0;
            for (unsigned i=0; i<sections_count; ++i) {
                Byte raw[64];
                if (!read(at+Prefix+16+i*64,raw,sizeof(raw))) return Outcome::Invalid;
                auto &s=sections[i];
                s.start=package_ref::Little(raw,8);
                const Size length=package_ref::Little(raw+8,8), mode=package_ref::Little(raw+16,8);
                if (s.start<previous || !length || s.start>size || length>size-s.start ||
                    (mode!=0 && mode!=1 && mode!=3 && mode!=4)) return Outcome::Invalid;
                s.end=s.start+length; s.mode=static_cast<unsigned>(mode);
                std::memcpy(s.key,raw+32,16);std::memcpy(s.nonce,raw+48,16);
                Erase(raw,sizeof(raw));
                previous=s.end;
            }
            const Size block_at=Prefix+16+count*64;
            if (sizeof(header)>packed-block_at || !read(at+block_at,header,sizeof(header)) ||
                std::memcmp(header,"NCZBLOCK",8) || header[8]!=2 || header[9]!=1 || header[10]!=0 ||
                header[11]<14 || header[11]>MaxShift) return Outcome::Invalid;
            shift=header[11];
            const Size body=size-Prefix, capacity=Size{1}<<shift;
            const Size n=package_ref::Little(header+12,4);
            if (!n || n>(1U<<20) || n!=(body-1)/capacity+1 || package_ref::Little(header+16,8)!=body ||
                n*4>packed-block_at-sizeof(header)) return Outcome::Invalid;
            blocks=static_cast<unsigned>(n);
            table=at+block_at+sizeof(header);
            payload=table+n*4;
            anchors.reset(new (std::nothrow) Size[(blocks+Group-1)/Group]);
            if (!anchors) return Outcome::NoMemory;
            Size cursor=payload;
            Byte lengths[Group*4];
            for (unsigned i=0;i<blocks;i+=Group) {
                const unsigned part=std::min<unsigned>(Group,blocks-i);
                anchors[i/Group]=cursor;
                if (!read(table+i*4ULL,lengths,part*4)) return Outcome::Invalid;
                for (unsigned j=0;j<part;++j) {
                    const auto bytes=package_ref::Little(lengths+j*4,4);
                    const auto expected=std::min<Size>(capacity,body-(Size(i+j)<<shift));
                    if (!bytes || bytes>expected || bytes>at+packed-cursor) return Outcome::Invalid;
                    cursor+=bytes;
                }
            }
            return cursor==at+packed ? Outcome::Ok : Outcome::Invalid;
        }

        template<class Read, class Decode, class Ctr>
        Outcome ReadBytes(Size offset, void *dest, std::size_t count, Read &read, Decode &decode, Ctr &ctr, Scratch &scratch) const {
            if (offset>logical || count>logical-offset || (count && !dest)) return Outcome::Invalid;
            auto *out=static_cast<Byte*>(dest);
            if (count && offset<Prefix) {
                const auto n=static_cast<std::size_t>(std::min<Size>(count, Prefix-offset));
                if (!read(member+offset,out,n)) return Outcome::Invalid;
                offset+=n; out+=n; count-=n;
            }
            while (count) {
                const Size relative=offset-Prefix, capacity=Size{1}<<shift;
                const auto block=static_cast<unsigned>(relative>>shift);
                const auto within=static_cast<unsigned>(relative&(capacity-1));
                const auto block_at=Prefix+(Size(block)<<shift);
                const auto output_size=static_cast<unsigned>(std::min<Size>(capacity,logical-block_at));
                const auto n=std::min<std::size_t>(count,output_size-within);
                if (!scratch.Reserve(output_size)) return Outcome::NoMemory;
                if (scratch.owner!=this || scratch.last_block!=block) {
                    scratch.Invalidate();
                    const unsigned first=block/Group*Group;
                    const unsigned length_count=block-first+1;
                    Byte lengths[Group*4];
                    if (!read(table+first*4ULL,lengths,length_count*4)) return Outcome::Invalid;
                    Size pos=anchors[block/Group];
                    for (unsigned i=0;i+1<length_count;++i) {
                        const auto bytes=package_ref::Little(lengths+4*i,4);
                        if (!bytes || bytes>capacity || pos>member+stored || bytes>member+stored-pos) return Outcome::Invalid;
                        pos+=bytes;
                    }
                    const auto bytes=package_ref::Little(lengths+4*(length_count-1),4);
                    if (!bytes || bytes>output_size || pos>member+stored || bytes>member+stored-pos) return Outcome::Invalid;
                    if (bytes==output_size) {
                        if (!read(pos,scratch.plain.get(),bytes)) return Outcome::Invalid;
                    } else {
                        if (!read(pos,scratch.encoded.get(),bytes) ||
                            !decode(scratch.plain.get(),output_size,scratch.encoded.get(),bytes)) return Outcome::Invalid;
                    }
                    // Reconstruct the encrypted bytes expected by the unchanged NCA
                    // reader. Offsets are absolute within the logical NCA.
                    for (unsigned i=0;i<sections_count;++i) {
                        const auto &s=sections[i];
                        const auto begin=std::max(block_at,s.start), end=std::min(block_at+output_size,s.end);
                        if (begin<end && (s.mode==3 || s.mode==4) &&
                            !ctr(scratch.plain.get()+(begin-block_at),end-begin,s.key,s.nonce,begin)) return Outcome::Invalid;
                    }
                    scratch.owner=this; scratch.last_block=block;
                }
                std::memcpy(out,scratch.plain.get()+within,n);
                offset+=n; out+=n; count-=n;
            }
            return Outcome::Ok;
        }
    };
}
