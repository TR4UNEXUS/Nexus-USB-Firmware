/* USB application routes, shared by both NCM database implementations. */
#pragma once
#include <stratosphere.hpp>
#include <stratosphere/ncm/ncm_usb_title_map.hpp>

namespace ams::ncm::impl {
    // Store one-based positions instead of ContentIds to keep the IPC stack small.
    // All structural and location checks precede the first publication callback.
    template<class Read, class Visit>
    Result VisitUsbApplicationRoutes(ProgramId base, size_t count, Read read, Visit visit, bool require_recent) {
        R_UNLESS(base.value && count && count <= UINT16_MAX, ncm::ResultContentNotFound());
        std::array<u16, 256> controls{}, programs{};
        ContentId meta = InvalidContentId;
        bool recent = false;
        size_t program_count = 0;
        u16 first_control_offset = 256;
        for (size_t i = 0; i < count; ++i) {
            ContentInfo info{};
            R_TRY(read(&info, i));
            R_UNLESS(info.GetId() != InvalidContentId && IsUsbContentLocationRegistered(info.GetId()), ncm::ResultContentNotFound());
            recent |= WasUsbContentRegisteredThisBoot(info.GetId());
            if (info.GetType() == ContentType::Meta) {
                R_UNLESS(meta == InvalidContentId, ncm::ResultContentNotFound());
                meta = info.GetId();
            } else if (info.GetType() == ContentType::Program || info.GetType() == ContentType::Control) {
                auto &slot = (info.GetType() == ContentType::Program ? programs : controls)[info.GetIdOffset()];
                R_UNLESS(slot == 0, ncm::ResultContentNotFound());
                slot = static_cast<u16>(i + 1);
                if (info.GetType() == ContentType::Program) ++program_count;
                else first_control_offset = std::min<u16>(first_control_offset, info.GetIdOffset());
            }
        }
        R_UNLESS((recent || !require_recent) && meta != InvalidContentId && first_control_offset < 256 &&
                 (program_count == 1 || (programs[0] && !(base.value & 255))), ncm::ResultContentNotFound());
        for (size_t i = 0; i < programs.size(); ++i) {
            if (programs[i]) {
                R_UNLESS(controls[i] || controls[0] || program_count == 1, ncm::ResultContentNotFound());
            }
        }
        for (size_t i = 0; i < programs.size(); ++i) {
            if (!programs[i]) continue;
            ContentInfo program{}, control{};
            R_TRY(read(&program, programs[i] - 1));
            const u16 common = controls[0] ? controls[0] : controls[first_control_offset];
            R_TRY(read(&control, (controls[i] ? controls[i] : common) - 1));
            R_TRY(visit(ProgramId{program_count == 1 ? base.value : base.value + i}, meta, control.GetId(), program.GetId()));
        }
        R_SUCCEED();
    }

    template<class Visit>
    Result VisitBufferedUsbRoutes(ProgramId base, const void *data, size_t size, Visit visit, bool require_recent = true) {
        R_UNLESS(data && size >= sizeof(ContentMetaHeader), ncm::ResultContentNotFound());
        ContentMetaHeader header{};
        std::memcpy(&header, data, sizeof(header));
        R_UNLESS(header.extended_header_size <= size - sizeof(header), ncm::ResultContentNotFound());
        const size_t offset = sizeof(header) + header.extended_header_size;
        R_UNLESS(header.content_count <= (size - offset) / sizeof(ContentInfo), ncm::ResultContentNotFound());
        const size_t end = offset + header.content_count * sizeof(ContentInfo);
        R_UNLESS(header.content_meta_count <= (size - end) / sizeof(ContentMetaInfo), ncm::ResultContentNotFound());
        auto read = [&](ContentInfo *out, size_t i) -> Result {
            std::memcpy(out, static_cast<const u8 *>(data) + offset + i * sizeof(*out), sizeof(*out));
            R_SUCCEED();
        };
        R_RETURN(VisitUsbApplicationRoutes(base, header.content_count, read, visit, require_recent));
    }

    inline Result PublishUsbRoute(ProgramId title, const ContentId &meta, const ContentId &control, const ContentId &program) {
        R_TRY(RegisterUsbTitleContent(title, meta, control, program));
        R_RETURN(RegisterUsbTitle(title));
    }

    inline bool HasSameRegisteredUsbApplicationMap(ProgramId title, const void *data, size_t size) {
        if (!IsUsbTitleMapped(title)) return false;
        auto matches = [&](ProgramId id, const ContentId &meta, const ContentId &control, const ContentId &program) -> Result {
            // Preserve older, menu-only maps on an identical metadata replay. Repair can fill their children.
            R_SUCCEED_IF(id.value != title.value && !IsUsbTitleMapped(id));
            ContentId m{}, c{}, p{};
            R_TRY(GetUsbTitleContentIds(id, &m, &c, &p));
            R_UNLESS(m == meta && c == control && p == program, ncm::ResultContentNotFound());
            R_SUCCEED();
        };
        return R_SUCCEEDED(VisitBufferedUsbRoutes(title, data, size, matches, false));
    }
}
