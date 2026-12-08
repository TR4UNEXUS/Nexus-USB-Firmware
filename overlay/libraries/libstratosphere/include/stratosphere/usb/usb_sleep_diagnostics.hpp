/* SPDX-License-Identifier: GPL-2.0-or-later */
#pragma once
#include <atomic>
#include <cstddef>
#include <cstdint>
namespace ams::usb::sleep_diagnostics {
    enum class SyncSense : std::uint32_t { Unavailable, Current, Deadline, QueryFailed, Invalid };
    struct SyncFailure {
        std::uint64_t when{}, elapsed{}, remaining{};
        std::uint32_t result{}, transport{}, context{};
        SyncSense sense{};
        std::uint32_t key{}, asc{}, ascq{};
    };
    void RecordSyncFailure(const SyncFailure &value);
    SyncFailure LastSyncFailure();
    inline bool ReadCurrentSense(const std::uint8_t *p, std::size_t n, SyncFailure &value) {
        if (!p || n < 8 || n < 8u + p[7]) return false;
        if ((p[0] & 0x7f) == 0x70 && p[7] >= 6) {
            value.key=p[2]&15; value.asc=p[12]; value.ascq=p[13];
        } else if ((p[0] & 0x7f) == 0x72) {
            value.key=p[1]&15; value.asc=p[2]; value.ascq=p[3];
        } else return false; // Deferred sense cannot identify this flush.
        return true;
    }
    enum PrepareStage : std::uint32_t {
        NoPrepare, CheckVolume, CaptureInterface, FlushVolume, CaptureSerial, WriteMarker,
        SyncDevice, VerifyMarker, ReadFingerprint, UseCheckpoint, Parked
    };
    inline std::atomic<std::uint32_t> prepare_stage{}, checkpoint_result{}, checkpoint_used{};
    inline std::atomic<std::uint32_t> phase{}, prepares{}, resumes{}, failures{}, last_result{};
    inline std::atomic<std::uint64_t> generation_before{}, generation_after{}, last_prepare_ns{}, last_resume_ns{};
    inline std::atomic<std::uint32_t> reset_attentions{}, ready_retries{}, identity_failures{};
    inline std::atomic<std::uint32_t> marker_armed{}, rebind_attempts{}, rebind_successes{}, rebind_stage{}, rebind_result{}, rebind_candidates{};
    inline std::atomic<std::uint32_t> rebind_queries{}, rebind_query_result{}, rebind_visible_max{}, rebind_exact_max{};
}
