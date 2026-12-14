#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// No filesystem reads or log writes for an applet launch. The catalogue is
// part of the read-only image so a missing SD file cannot enable every title.
static const uint64_t nx_game_ids[] = {
#include "games_only_ids.inc"
};

static inline bool nx_known_game(uint64_t id) {
    // Multi-program titles (collections) use the low byte as program index.
    // Don't mask the update/DLC bits. Only a listed base can be eligible.
    const uint64_t base = id & ~UINT64_C(0xff);
    if ((base >> 48) != 0x0100 || base <= UINT64_C(0x010000000000ffff)
        || (base & UINT64_C(0x1fff)) != 0) return false;
    size_t lo = 0, hi = sizeof(nx_game_ids) / sizeof(nx_game_ids[0]);
    while (lo < hi) {
        const size_t mid = lo + (hi - lo) / 2;
        if (nx_game_ids[mid] == base) return true;
        if (nx_game_ids[mid] < base) lo = mid + 1;
        else hi = mid;
    }
    return false;
}

// Same layout as Atmosphere 1.12.3's pm::info::GetProcessInfo.
// NX5 represents USB and Direct Play launches through normal storage IDs.
typedef struct {
    NcmProgramLocation location;
    u64 keys_held;
    u64 flags;
} NxLaunchInfo;
_Static_assert(sizeof(NxLaunchInfo) == 32 && offsetof(NxLaunchInfo, flags) == 24,
               "Unexpected Atmosphere launch metadata layout");

static inline bool nx_launch_allowed(const NxLaunchInfo *info) {
    // OverrideStatusFlag_Hbl, including title override via R. Test the actual
    // launch mode, not the state of the controller or just the host game ID.
    if (!info || (info->flags & 1u)) return false;
    switch (info->location.storageID) {
        case NcmStorageId_GameCard:
        case NcmStorageId_BuiltInUser:
        case NcmStorageId_SdCard:
            return nx_known_game(info->location.program_id);
        default:
            return false;
    }
}

// Read-only application identity check, before all SaltyNX launch handling.
// Only the current application can be eligible. A keyboard, HOME or Album
// started while a game is running must never inherit its approval.
static bool nx_games_only(u64 candidate) {
    if (candidate <= 0x80 || R_FAILED(pmdmntInitialize())) return false;
    u64 current = 0;
    Result rc = pmdmntGetApplicationProcessId(&current);
    pmdmntExit();
    if (R_FAILED(rc) || candidate != current) return false;

    if (R_FAILED(pminfoInitialize())) return false;
    NxLaunchInfo info = {0};
    rc = serviceDispatchInOut(pminfoGetServiceSession(), 65002, candidate, info);
    pminfoExit();
    return R_SUCCEEDED(rc) && nx_launch_allowed(&info);
}
