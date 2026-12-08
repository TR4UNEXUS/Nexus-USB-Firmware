// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <stratosphere/usb/usb_package_blocks.hpp>
#include <array>

namespace ams::usb::package_solid {
using Size = std::uint64_t;
using Byte = std::uint8_t;
using Outcome = package_blocks::Outcome;
using package_ref::Little;
inline constexpr Size Prefix = 0x4000, Header = 160, SpanSize = 24, HuffSize = 32;
inline constexpr unsigned MaxLiteral = 128 * 1024;
constexpr bool Fits(Size start, Size count, Size total) { return start <= total && count <= total-start; }

// USB lookups should not turn every short LZ sequence into a physical read.
// The tables live on the drive. A bounded set of pages and a decoded literal
// block are shared by all open routes and discarded when the route changes.
template<unsigned PageBytes, unsigned Count>
struct Pages {
    struct Page { Size number{}; bool valid{}; Byte bytes[PageBytes]; };
    std::array<Page, Count> pages;
    void Clear() { for (auto &p : pages) p.valid = false; }
    template<class Read>
    bool Copy(Size offset, void *dest, size_t n, Size length, Read &read) {
        if (!Fits(offset,n,length)) return false;
        auto *out = static_cast<Byte *>(dest);
        if (n >= 2*PageBytes) return read(offset,out,n);
        while (n) {
            const Size index = offset/PageBytes, start = index*PageBytes;
            auto &page = pages[index%Count];
            if (!page.valid || page.number != index) {
                page.valid = false;
                if (!read(start,page.bytes,static_cast<size_t>(std::min<Size>(PageBytes,length-start)))) return false;
                page.number=index; page.valid=true;
            }
            const auto within = static_cast<size_t>(offset-start), copy = std::min(n,PageBytes-within);
            std::memcpy(out,page.bytes+within,copy);
            out+=copy; offset+=copy; n-=copy;
        }
        return true;
    }
};

struct Span { Size start{},end{},origin{},ordinal{}; unsigned kind{},huff{}; };
inline constexpr unsigned PageRows = 256, MaxVarPage = PageRows*30;
class Index;
class Scratch {
    friend class Index;
    struct Buffers {
        Pages<4096,64> side;
        Pages<8192,16> source;
        // Literal sections often decode to under a kilobyte. Keep as many as
        // fit, so a match alternating between two trees doesn't keep fetching
        // and decompressing those same two sections over USB.
        Byte literals[2*MaxLiteral], packed[MaxLiteral], tree[256];
        struct LiteralEntry { Size tag; unsigned offset, size; };
        std::array<LiteralEntry,128> literal_entries;
        unsigned literal_cursor{};
        Span hot{};
        struct Extents { Size tag; Span rows[PageRows]; };
        std::array<Extents,16> extents;
        // Recent terminal locations, keyed by logical address. Only resolved
        // offsets are cached, so crypto is still applied at the requested offset.
        std::array<Span,2048> resolved;
        Byte var_page[MaxVarPage];
    };
    std::unique_ptr<Buffers> buffers;
    const Index *owner{};
public:
    void Invalidate() { owner=nullptr; }
private:
    bool Bind(const Index *next) {
        if (!buffers) buffers.reset(new(std::nothrow) Buffers);
        if (!buffers) return false;
        if (owner!=next) {
            buffers->side.Clear(); buffers->source.Clear();
            buffers->hot={}; buffers->literal_cursor=0;
            for (auto &l : buffers->literal_entries) l.tag=UINT64_MAX;
            for (auto &p : buffers->extents) p.tag=UINT64_MAX;
            for (auto &s : buffers->resolved) s={};
            owner=next;
        }
        return true;
    }
};

class Index {
    Size member{}, stored{}, logical{}, side_length{}, spans{}, huffs{}, sections{}, payload{};
    Size page_count{}, huff_at{};
    bool compact{};
    bool Valid(const Span &span) const {
        if (span.start<Prefix || span.start>=span.end || span.end>logical || span.kind>3) return false;
        if (span.kind==2) return span.huff<huffs;
        if (span.huff) return false;
        if (span.kind==3) return span.origin>=Prefix && span.origin<span.start;
        return span.origin>=payload && Fits(span.origin,span.kind==0 ? span.end-span.start : 1,stored);
    }
    static bool Var(const Byte *&p,const Byte *end,Size &value) {
        value=0;
        for (unsigned shift=0;shift<64 && p!=end;shift+=7) {
            const unsigned b=*p++;
            if (shift==63 && b>1) return false;
            value|=Size(b&127)<<shift;
            if (!(b&128)) return shift==0 || b!=0;
        }
        return false;
    }
    static bool Advance(Size &value,Size zig) {
        const Size delta=zig>>1;
        if (zig&1) {
            if (value<=delta) return false;
            value-=delta+1;
        } else {
            if (value>UINT64_MAX-delta) return false;
            value+=delta;
        }
        return true;
    }
    template<class Side>
    bool PageInfo(Size page,Size &last,Size &at,Side &side,Scratch::Buffers &c) const {
        Byte info[16];
        if (page>=page_count || !c.side.Copy(Header+page*16,info,16,side_length,side)) return false;
        last=Little(info,8); at=Little(info+8,8);
        return last>Prefix && last<=logical && at>=Header+16*page_count && at<huff_at;
    }
    template<class Side>
    bool LoadPage(Size page, Side &side, Scratch::Buffers &c) const {
        auto &entry=c.extents[page%c.extents.size()];
        if (entry.tag==page) return true;
        entry.tag=UINT64_MAX;
        Size last{},at{},start=Prefix,stop=huff_at,unused{};
        if (!PageInfo(page,last,at,side,c) ||
            (page && !PageInfo(page-1,start,unused,side,c)) ||
            (page+1<page_count && !PageInfo(page+1,unused,stop,side,c)) ||
            start>=last || at>=stop || stop-at>MaxVarPage ||
            !c.side.Copy(at,c.var_page,stop-at,side_length,side)) return false;
        const Byte *pos=c.var_page, *end=pos+(stop-at);
        Size previous_source=0,previous_tree=0,first=page*PageRows;
        const auto count=std::min<Size>(PageRows,spans-first);
        for (unsigned i=0;i<count;++i) {
            Size code{},arg{},tree=0;
            if (!Var(pos,end,code) || !Var(pos,end,arg)) return false;
            const unsigned kind=code&3;
            const Size length=(code>>2)+1;
            if (!Fits(start,length,last)) return false;
            if (kind<=1) {
                if (!Advance(previous_source,arg)) return false;
                arg=previous_source;
            } else if (kind==2) {
                if (!Var(pos,end,tree) || !Advance(previous_tree,tree) || previous_tree>UINT32_MAX) return false;
                tree=previous_tree;
            } else {
                if (arg>=start-Prefix) return false;
                arg=start-arg-1;
            }
            auto &s=entry.rows[i];
            s={start,start+length,arg,first+i,kind,static_cast<unsigned>(tree)};
            if (!Valid(s)) return false;
            start=s.end;
        }
        if (start!=last || pos!=end) return false;
        entry.tag=page;
        return true;
    }
    template<class Side>
    bool Row(Size ordinal, Span &span, Side &side, Scratch::Buffers &cache) const {
        if (compact) {
            const Size page=ordinal/PageRows;
            if (ordinal>=spans || !LoadPage(page,side,cache)) return false;
            span=cache.extents[page%cache.extents.size()].rows[ordinal%PageRows];
            return true;
        }
        Byte record[SpanSize];
        if (ordinal>=spans || !cache.side.Copy(Header+ordinal*SpanSize,record,sizeof(record),side_length,side)) return false;
        Size start=Prefix;
        if (ordinal) {
            Byte previous[8];
            if (!cache.side.Copy(Header+(ordinal-1)*SpanSize,previous,8,side_length,side)) return false;
            start=Little(previous,8);
        }
        span={start,Little(record,8),Little(record+8,8),ordinal,
              static_cast<unsigned>(Little(record+16,4)),static_cast<unsigned>(Little(record+20,4))};
        return Valid(span);
    }
    template<class Side>
    bool Find(Size pos, Span &s, Side &side, Scratch::Buffers &cache) const {
        s=cache.hot;
        if (s.start<=pos && pos<s.end) return true;
        if (pos==s.end && s.end) {
            if (!Row(s.ordinal+1,s,side,cache) || s.start!=pos) return false;
        } else if (compact) {
            // Repeated lookups normally stay in a small set of decoded pages.
            Size page=UINT64_MAX;
            for (const auto &p : cache.extents) {
                if (p.tag==UINT64_MAX) continue;
                const Size n=std::min<Size>(PageRows,spans-p.tag*PageRows);
                if (p.rows[0].start<=pos && pos<p.rows[n-1].end) { page=p.tag; break; }
            }
            if (page==UINT64_MAX) {
                Size lo=0,hi=page_count;
                while (lo<hi) {
                    const Size mid=lo+(hi-lo)/2;
                    Size last{},at{};
                    if (!PageInfo(mid,last,at,side,cache)) return false;
                    if (pos<last) hi=mid; else lo=mid+1;
                }
                page=lo;
                if (page>=page_count || !LoadPage(page,side,cache)) return false;
            }
            const auto &rows=cache.extents[page%cache.extents.size()].rows;
            const Size n=std::min<Size>(PageRows,spans-page*PageRows);
            const auto *row=std::upper_bound(rows,rows+n,pos,[](Size p,const Span &r){ return p<r.end; });
            if (row==rows+n || pos<row->start) return false;
            s=*row;
        } else {
            Size lo=0,hi=spans;
            while (lo<hi) {
                const Size mid=lo+(hi-lo)/2;
                Byte bytes[8];
                if (!cache.side.Copy(Header+mid*SpanSize,bytes,8,side_length,side)) return false;
                if (Little(bytes,8)<=pos) lo=mid+1; else hi=mid;
            }
            if (!Row(lo,s,side,cache) || pos<s.start || pos>=s.end) return false;
        }
        cache.hot=s;
        return true;
    }
    template<class Source,class Side,class Huff>
    bool Literal(const Span &s, Size relative, Byte *out, size_t n, Source &source, Side &side, Huff &huff, Scratch::Buffers &c) const {
        auto &entry=c.literal_entries[s.huff%c.literal_entries.size()];
        if (entry.tag==s.huff) {
            if (!Fits(s.origin,s.end-s.start,entry.size)) return false;
            std::memcpy(out,c.literals+entry.offset+s.origin+relative,n);
            return true;
        }
        Byte row[HuffSize];
        if (!c.side.Copy(huff_at+s.huff*HuffSize,row,sizeof(row),side_length,side)) return false;
        const auto tree_at=Little(row,8), tree_n=Little(row+8,4), streams=Little(row+12,4);
        const auto data_at=Little(row+16,8), data_n=Little(row+24,4), output_n=Little(row+28,4);
        if (!tree_n || tree_n>sizeof(c.tree) || !data_n || data_n>MaxLiteral ||
            !output_n || output_n>MaxLiteral || (streams!=1 && streams!=4) ||
            tree_at<payload || data_at<payload || !Fits(tree_at,tree_n,stored) || !Fits(data_at,data_n,stored) ||
            !Fits(s.origin,s.end-s.start,output_n)) return false;
        const unsigned begin=c.literal_cursor+output_n<=sizeof(c.literals) ? c.literal_cursor : 0;
        for (auto &v : c.literal_entries) {
            if (v.tag!=UINT64_MAX && begin<v.offset+v.size && v.offset<begin+output_n) v.tag=UINT64_MAX;
        }
        if (!c.source.Copy(tree_at,c.tree,tree_n,stored,source) ||
            !c.source.Copy(data_at,c.packed,data_n,stored,source) ||
            !huff(c.literals+begin,output_n,c.tree,tree_n,c.packed,data_n,streams==4)) return false;
        entry={s.huff,begin,static_cast<unsigned>(output_n)};
        c.literal_cursor=begin+output_n;
        std::memcpy(out,c.literals+begin+s.origin+relative,n);
        return true;
    }
    template<class Source,class Side,class Huff>
    bool Plain(Size begin, Byte *out, size_t count, Source &source, Side &side, Huff &huff, Scratch::Buffers &cache) const {
        const Size end=begin+count;
        for (Size target=begin; target<end;) {
            Size pos=target;
            size_t n=static_cast<size_t>(end-target);
            size_t tile=0;
            Size trail[16];
            unsigned used=0;
            // Matches always point backwards. The defensive hop bound prevents
            // malformed or pathological indexes from pinning the volume mutex.
            for (unsigned hops=0;;++hops) {
                if (hops>=4096) return false;
                if (pos>=begin && pos<target) {
                    n=std::min<Size>(n,target-pos);
                    std::memcpy(out+(target-begin),out+(pos-begin),n);
                    break;
                }
                Span s=cache.resolved[(pos>>4)%cache.resolved.size()];
                if ((pos<s.start || pos>=s.end) && !Find(pos,s,side,cache)) return false;
                const Size within=pos-s.start;
                n=std::min<Size>(n,s.end-pos);
                Byte *dst=out+(target-begin);
                if (s.kind==0) {
                    if (!cache.source.Copy(s.origin+within,dst,n,stored,source)) return false;
                } else if (s.kind==1) {
                    Byte value{};
                    if (!cache.source.Copy(s.origin,&value,1,stored,source)) return false;
                    std::memset(dst,value,n);
                } else if (s.kind==2) {
                    if (!Literal(s,within,dst,n,source,side,huff,cache)) return false;
                } else {
                    const Size distance=s.start-s.origin, phase=within%distance;
                    // Once one full period is known, duplicate it from the
                    // caller's output without walking the same match repeatedly.
                    if (!hops && n>distance && !phase) tile=n;
                    if (used<std::size(trail)) trail[used++]=pos;
                    pos=s.origin+phase;
                    n=std::min<Size>(n,distance-phase);
                    continue;
                }
                for (unsigned i=0;i<used;++i) {
                    const Size p=trail[i];
                    cache.resolved[(p>>4)%cache.resolved.size()]={p,p+n,s.origin+(s.kind==1 ? 0 : within),
                                                                  0,s.kind,s.huff};
                }
                break;
            }
            if (!n) return false;
            if (tile) {
                Span s;
                if (!Find(target,s,side,cache) || s.kind!=3) return false;
                if (n==s.start-s.origin) {
                    auto *dst=out+(target-begin);
                    while (n<tile) {
                        const size_t extra=std::min(n,tile-n);
                        std::memcpy(dst+n,dst,extra); n+=extra;
                    }
                }
            }
            target+=n;
        }
        return true;
    }

    template<class Source,class Ctr>
    bool Encrypt(Size pos,Byte* out,size_t count,Source& source,Ctr& ctr,Scratch::Buffers& cache) const {
        // Use the original section keys in memory. The index contains no keys.
        Size low=0,high=sections;
        auto get=[&](Size i,Byte (&row)[64])->bool {
            return cache.source.Copy(Prefix+16+i*64,row,sizeof(row),stored,source);
        };
        while (low<high) {
            const Size mid=low+(high-low)/2;
            Byte row[64];
            if (!get(mid,row)) return false;
            const Size start=Little(row,8),len=Little(row+8,8);
            if (!Fits(start,len,logical)) return false;
            if (start+len<=pos) low=mid+1; else high=mid;
        }
        Size previous=0;
        for (Size i=low;i<sections;++i) {
            Byte row[64];
            if (!get(i,row)) return false;
            const Size start=Little(row,8),len=Little(row+8,8),mode=Little(row+16,8);
            if (!Fits(start,len,logical) || start<previous || (mode!=0 && mode!=1 && mode!=3 && mode!=4)) return false;
            previous=start+len;
            if (start>=pos+count) break;
            const Size a=std::max(pos,start), b=std::min(pos+count,start+len);
            if (b>a && (mode==3 || mode==4) && !ctr(out+(a-pos),b-a,row+32,row+48,a)) return false;
        }
        return true;
    }
public:
    template<class Read,class Side>
    Outcome Open(Size at,Size packed,Size size,Size index_bytes,const Byte* id,Read& read,Side& side) {
        if (!id || size<=Prefix || packed<Prefix+16+64+8 || at>UINT64_MAX-packed || index_bytes<Header) return Outcome::Invalid;
        Byte h[Header],z[16],last[8];
        if (!side(0,h,sizeof(h)) || std::memcmp(h,"NXSLIDX1",8) ||
            (Little(h+8,4)!=1 && Little(h+8,4)!=2) || Little(h+12,4)!=Header ||
            Little(h+16,8)!=packed || Little(h+24,8)!=size || std::memcmp(id,h+48,16) || std::memcmp(id,h+64,16) ||
            !read(at+Prefix,z,16) || std::memcmp(z,"NCZSECTN",8)) return Outcome::Invalid;
        sections=Little(z+8,8);
        spans=Little(h+32,8); huffs=Little(h+40,8);
        if (!sections || sections>262144 || sections>(packed-Prefix-16-8)/64 || !spans ||
            spans>size-Prefix || huffs>(index_bytes-Header)/HuffSize) return Outcome::Invalid;
        huff_at=index_bytes-huffs*HuffSize;
        compact=Little(h+8,4)==2;
        page_count=(spans-1)/PageRows+1;
        if (compact) {
            Byte first_at[8];
            if (page_count>(huff_at-Header)/16 || spans>(huff_at-Header-16*page_count)/2 ||
                !side(Header+8,first_at,8) || Little(first_at,8)!=Header+16*page_count ||
                !side(Header+(page_count-1)*16,last,8)) return Outcome::Invalid;
        } else if (spans>(huff_at-Header)/SpanSize || Header+spans*SpanSize!=huff_at ||
                   !side(Header+(spans-1)*SpanSize,last,8)) return Outcome::Invalid;
        if (Little(last,8)!=size) return Outcome::Invalid;
        member=at; stored=packed; logical=size; side_length=index_bytes;
        payload=Prefix+16+64*sections;
        return Outcome::Ok;
    }
    template<class Read,class Side,class Huff,class Ctr>
    Outcome ReadBytes(Size offset, void *dest, size_t count, Read &read, Side &side, Huff &huff, Ctr &ctr, Scratch &scratch) const {
        if (!logical || !Fits(offset,count,logical) || (count && !dest)) return Outcome::Invalid;
        if (!count) return Outcome::Ok;
        if (!scratch.Bind(this)) return Outcome::NoMemory;
        auto &cache=*scratch.buffers;
        // Cap uncached I/O under the volume lock even for a hostile index.
        Size budget=1;
        auto source=[&](Size o, void *buf, size_t n){ if (!budget) return false; --budget; return Fits(o,n,stored) && read(member+o,buf,n); };
        auto table=[&](Size o, void *buf, size_t n){ if (!budget) return false; --budget; return side(o,buf,n); };
        auto *out=static_cast<Byte*>(dest);
        if (offset<Prefix) {
            const auto n=static_cast<size_t>(std::min<Size>(count,Prefix-offset));
            if (!source(offset,out,n)) return Outcome::Invalid;
            offset+=n; out+=n; count-=n;
        }
        while (count) {
            const size_t portion=std::min<size_t>(count,65536);
            budget=4096+portion*4;
            if (!Plain(offset,out,portion,source,table,huff,cache) || !Encrypt(offset,out,portion,source,ctr,cache))
                return Outcome::Invalid;
            offset+=portion; out+=portion; count-=portion;
        }
        return Outcome::Ok;
    }
};
}
