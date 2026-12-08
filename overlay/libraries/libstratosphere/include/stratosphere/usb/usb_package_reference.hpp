// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace ams::usb::package_ref {

    // Stored as a regular file at the normal registered content path. All
    // integers are little-endian on the wire (Horizon and the Windows writer).
    struct Descriptor {
        char magic[8];
        std::uint32_t version;
        std::uint32_t reserved;
        std::uint64_t package_size;
        std::uint64_t offset;
        std::uint64_t size;
        std::uint8_t content_id[16];
        char path[456];
    };
    static_assert(sizeof(Descriptor) == 512 && offsetof(Descriptor, path) == 56);
    inline constexpr char Magic[] = "NXPKREF1";
    inline constexpr unsigned Capability = 2;
    inline constexpr unsigned SolidIndexCapability = 8;
    inline constexpr char SolidIndexPrefix[] = "/nexus/game-index/v1/";
    using SolidIndexPath = char[sizeof(SolidIndexPrefix)-1+32+1+16+1+16+sizeof(".nxi")];

    inline void FormatSolidIndexPath(SolidIndexPath &out, const Descriptor &descriptor) {
        constexpr char digits[] = "0123456789abcdef";
        std::memcpy(out, SolidIndexPrefix, sizeof(SolidIndexPrefix)-1);
        auto pos = sizeof(SolidIndexPrefix)-1;
        for (const auto value : descriptor.content_id) {
            out[pos++] = digits[value >> 4];
            out[pos++] = digits[value & 15];
        }
        for (auto field : {descriptor.package_size, descriptor.offset}) {
            out[pos++] = '-';
            for (int shift = 60; shift >= 0; shift -= 4) out[pos++] = digits[(field >> shift) & 15];
        }
        std::memcpy(out + pos, ".nxi", sizeof(".nxi"));
    }

    inline int Hex(char c) {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return 10 + c - 'a';
        if (c >= 'A' && c <= 'F') return 10 + c - 'A';
        return -1;
    }

    inline bool EqualAscii(const char *value, const char *pattern, std::size_t length) {
        for (std::size_t i = 0; i < length; ++i) {
            char c = value[i];
            if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
            if (c != pattern[i]) return false;
        }
        return true;
    }

    inline constexpr std::size_t RegisteredPathLength = sizeof("/registered/000000FF/") - 1 + 32 + 4;

    inline bool RegisteredId(const char *path, std::uint8_t (&id)[16]) {
        if (!path || std::strlen(path) != RegisteredPathLength || !EqualAscii(path, "/registered/000000", 18) ||
            Hex(path[18]) < 0 || Hex(path[19]) < 0 || path[20] != '/' || !EqualAscii(path + 53, ".nca", 4)) return false;
        for (unsigned i = 0; i < 16; ++i) {
            const int hi = Hex(path[21 + i * 2]), lo = Hex(path[22 + i * 2]);
            if (hi < 0 || lo < 0) return false;
            id[i] = static_cast<std::uint8_t>((hi << 4) | lo);
        }
        return true;
    }

    inline bool SafePackagePath(const char *path, std::size_t length) {
        if (length < 6 || length > 255 || path[0] != '/') return false;
        if (!EqualAscii(path + length - 4, ".nsp", 4) && !EqualAscii(path + length - 4, ".xci", 4) &&
            !EqualAscii(path + length - 4, ".nsz", 4) && !EqualAscii(path + length - 4, ".xcz", 4)) return false;
        std::size_t start = 1;
        for (std::size_t i = 1; i <= length; ++i) {
            if (i != length && path[i] != '/') {
                const auto c = static_cast<unsigned char>(path[i]);
                if (c < 0x20 || c == 0x7f || std::strchr(":\\*?\"<>|", c)) return false;
                continue;
            }
            // FatFs also strips trailing spaces and dots. Reject ambiguous DOS paths.
            if (i == start || path[i-1] == '.' || path[i-1] == ' ') return false;
            start = i + 1;
        }
        return true;
    }

    inline bool ValidDescriptor(const Descriptor &d, const std::uint8_t (&id)[16]) {
        const auto *end = static_cast<const char *>(std::memchr(d.path, 0, sizeof(d.path)));
        return std::memcmp(d.magic, Magic, sizeof(d.magic)) == 0 && ((d.version == 1 && d.reserved == 0) || (d.version == 2 && d.reserved == 1) ||
               (d.version == 3 && d.reserved == 2)) &&
               !std::memcmp(d.content_id, id, sizeof(id)) && end && SafePackagePath(d.path, end - d.path) &&
               d.size >= 0xc00 && d.package_size <= INT64_MAX && d.offset <= d.package_size &&
               d.size <= INT64_MAX && (d.version != 1 || d.size <= d.package_size - d.offset);
    }

    inline std::uint64_t Little(const std::uint8_t *p, unsigned bytes) {
        std::uint64_t v = 0;
        for (unsigned i = 0; i < bytes; ++i) v |= std::uint64_t(p[i]) << (8 * i);
        return v;
    }

    inline bool MemberName(const char *name, std::size_t len, const std::uint8_t (&id)[16], bool compressed) {
        if (len != 36 && len != 41) return false;
        for (unsigned i = 0; i < 16; ++i)
            if (Hex(name[2*i]) != (id[i] >> 4) || Hex(name[2*i+1]) != (id[i] & 15)) return false;
        return len == 36 ? EqualAscii(name+32, compressed ? ".ncz" : ".nca", 4)
                         : EqualAscii(name+32, compressed ? ".cnmt.ncz" : ".cnmt.nca", 9);
    }

    struct Range { std::uint64_t start, size; };

    // Bound each table, string and member to its immediate partition. Read only
    // the file table and candidate names, never NCA payloads during resolution.
    template<class Read>
    bool FindInPartition(Read &read, Range region, bool hfs, const Descriptor &d, Range *secure,
                         std::uint64_t max_header = UINT64_MAX, Range *stored = nullptr,
                         bool allow_trimmed_secure = false) {
        std::uint8_t header[16];
        if (region.size < sizeof(header) || !read(region.start, header, sizeof(header)) ||
            std::memcmp(header, hfs ? "HFS0" : "PFS0", 4)) return false;
        const auto count = Little(header+4,4), strings = Little(header+8,4);
        const unsigned stride = hfs ? 64 : 24;
        if (!count || count > 65536 || !strings || strings > 8 * 1024 * 1024) return false;
        const auto names = sizeof(header) + count*stride, data = names + strings;
        if (data > region.size || data > max_header) return false;
        bool found = false;
        std::uint64_t next_member=UINT64_MAX, matched_size=0;
        std::uint8_t block[8*64];
        for (std::uint64_t i = 0; i < count;) {
            const auto n = std::min<std::uint64_t>(count-i, 8);
            if (!read(region.start + sizeof(header) + i*stride, block, n*stride)) return false;
            for (unsigned j=0; j<n; ++j) {
                auto *e = block + j*stride;
                const auto rel = Little(e,8), str = Little(e+16,4);
                auto size = Little(e+8,8);
                if (rel > region.size-data || str >= strings) return false;
                const auto available = region.size-data-rel;
                if (size > available) {
                    // Some trimmed cards count a final padding sector in the outer secure
                    // partition. The card endpoint and every nested payload must still fit.
                    char part[7];
                    if (!secure || !allow_trimmed_secure || size % 512 || size-available != 512 ||
                        strings-str < sizeof(part) || !read(region.start+names+str,part,sizeof(part)) ||
                        std::memcmp(part,"secure",sizeof(part))) return false;
                    size = available;
                }
                const auto at = region.start + data + rel;
                if (!secure && at != d.offset) {
                    // Until the directory supplies a compressed member's actual
                    // extent, its logical length is not a valid archive bound.
                    if (size && at < d.offset && d.offset < at+size) return false;
                    if (size && at > d.offset) next_member=std::min(next_member,at);
                    continue;
                }
                if (!secure && d.version == 1 && size != d.size) return false;
                char name[42]{};
                const auto bytes = std::min<std::uint64_t>(sizeof(name), strings-str);
                if (!read(region.start+names+str,name,bytes)) return false;
                const auto *end = static_cast<const char*>(std::memchr(name,0,bytes));
                if (secure) {
                    if (!end || end-name != 6 || std::memcmp(name,"secure",6)) continue;
                    *secure = {at, size};
                } else if (!end || !MemberName(name,end-name,d.content_id, d.version != 1)) return false;
                if (!secure) {
                    matched_size=size;
                    if (stored) *stored = {at,size};
                }
                if (found) return false;
                found = true;
            }
            i+=n;
        }
        return found && (secure || matched_size <= next_member-d.offset);
    }

    template<class Read>
    bool ValidateContainer(const Descriptor &d, Read &&read, Range *stored = nullptr) {
        const char *ext=d.path+std::strlen(d.path)-4;
        const bool xci = EqualAscii(ext,".xci",4) || EqualAscii(ext,".xcz",4);
        if (!xci) return FindInPartition(read, {0,d.package_size}, false, d, nullptr, UINT64_MAX, stored);
        for (const std::uint64_t prefix : {0,0x1000}) {
            std::uint8_t header[64];
            const auto hdr = prefix+0x100;
            if (hdr > d.package_size || sizeof(header)>d.package_size-hdr) continue;
            if (!read(hdr,header,sizeof(header))) return false;
            if (std::memcmp(header,"HEAD",4)) continue;
            const auto root = Little(header+0x30,8), table_bytes = Little(header+0x38,8);
            if (root < 0x200 || root > d.package_size-prefix || table_bytes > d.package_size-prefix-root) return false;
            const auto card_bytes = d.package_size-prefix;
            const bool trimmed = EqualAscii(ext,".xci",4) && card_bytes % 512 == 0 &&
                                 Little(header+0x18,8) == card_bytes/512-1;
            Range secure{};
            return FindInPartition(read, {prefix+root,card_bytes-root}, true, d, &secure, table_bytes, nullptr, trimmed) &&
                   FindInPartition(read, secure, true, d, nullptr, UINT64_MAX, stored);
        }
        return false;
    }

}
