// SPDX-License-Identifier: GPL-2.0-or-later
// Included by the existing standard-Zstd translation unit to share its decoder.
#include <stratosphere/usb/usb_package_codec.hpp>

namespace ams::usb::package_codec {
    bool DecodeLiterals(void *workspace, std::size_t workspace_size, void *out, std::size_t expected,
                        const void *tree, std::size_t tree_size, const void *input, std::size_t input_size, bool four) {
        constexpr size_t slots = HUF_DTABLE_SIZE(HUF_TABLELOG_MAX);
        constexpr size_t table_bytes = slots * sizeof(HUF_DTable);
        if (!workspace || (reinterpret_cast<std::uintptr_t>(workspace) & 7) ||
            workspace_size < table_bytes + HUF_DECOMPRESS_WORKSPACE_SIZE || !out || !tree || !input ||
            !tree_size || tree_size > 256 || !expected || expected > (128U << 10) ||
            !input_size || input_size > (128U << 10)) return false;
        auto *table = static_cast<HUF_DTable *>(workspace);
        table[0] = HUF_TABLELOG_MAX * 0x01000001U;
        auto *scratch = table + slots;
        if (HUF_readDTableX1_wksp(table, tree, tree_size, scratch, HUF_DECOMPRESS_WORKSPACE_SIZE, 0) != tree_size) return false;
        const auto actual = four ? HUF_decompress4X_usingDTable(out, expected, input, input_size, table, 0)
                                 : HUF_decompress1X_usingDTable(out, expected, input, input_size, table, 0);
        return actual == expected;
    }

    bool Decompress(void *workspace, std::size_t workspace_size, void *out, std::size_t expected,
                    const void *input, std::size_t input_size) {
        if (!workspace || (reinterpret_cast<std::uintptr_t>(workspace) & 7) ||
            workspace_size < ZSTD_estimateDCtxSize() || !out || !input ||
            !expected || expected > MaxBlockBytes || !input_size || input_size > MaxBlockBytes) return false;
        ZSTD_FrameHeader frame{};
        if (ZSTD_getFrameHeader(&frame, input, input_size) != 0 || frame.frameType != ZSTD_frame ||
            frame.dictID || frame.windowSize > MaxBlockBytes ||
            (frame.frameContentSize != ZSTD_CONTENTSIZE_UNKNOWN && frame.frameContentSize != expected)) return false;
        if (ZSTD_findFrameCompressedSize(input, input_size) != input_size) return false;
        auto *context = ZSTD_initStaticDCtx(workspace, workspace_size);
        if (!context) return false;
        return ZSTD_decompressDCtx(context, out, expected, input, input_size) == expected;
    }

    bool ApplyCtr(void *data, std::size_t bytes, const std::uint8_t key[16],
                  const std::uint8_t nonce[16], std::uint64_t absolute_nca_offset) {
        if ((!data && bytes) || !key || !nonce || absolute_nca_offset > INT64_MAX ||
            bytes > static_cast<std::uint64_t>(INT64_MAX) - absolute_nca_offset) return false;
        if (!bytes) return true;
        // NCZ stores the high half of the NCA counter. Its low half is the
        // big-endian AES block number relative to the beginning of the NCA.
        std::uint8_t counter[16];
        std::memcpy(counter, nonce, 8);
        auto block = absolute_nca_offset / 16;
        for (unsigned i = 0; i < 8; ++i) {
            counter[15 - i] = static_cast<std::uint8_t>(block);
            block >>= 8;
        }
        crypto::Aes128CtrEncryptor aes;
        aes.Initialize(key, 16, counter, sizeof(counter), absolute_nca_offset % 16);
        return aes.Update(data, bytes, data, bytes) == bytes;
    }
}
