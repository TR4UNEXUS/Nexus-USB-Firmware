// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstddef>
#include <cstdint>

namespace ams::usb::package_codec {
    inline constexpr std::size_t WorkspaceSize = 128 * 1024;
    inline constexpr std::size_t MaxBlockBytes = 1024 * 1024;

    bool Decompress(void *workspace, std::size_t workspace_size, void *out, std::size_t expected,
                    const void *input, std::size_t input_size);
    bool DecodeLiterals(void *workspace, std::size_t workspace_size, void *out, std::size_t expected,
                        const void *tree, std::size_t tree_size, const void *input, std::size_t input_size, bool four);
    bool ApplyCtr(void *data, std::size_t bytes, const std::uint8_t key[16],
                  const std::uint8_t nonce[16], std::uint64_t absolute_nca_offset);
}
