// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <switch.h>

namespace netplay {
struct LanStatus {
    Result result{};
    int state{-1};
    bool address{};
    unsigned waited_ms{};
};

class LanRequest {
    NifmRequest request{};
    bool initialized{};
public:
    void Close() {
        if (serviceIsActive(&request.s)) nifmRequestClose(&request);
        if (initialized) nifmExit();
        initialized = false;
    }

    LanStatus Acquire(bool reconnect) {
        LanStatus status;
        if (!initialized) {
            status.result = nifmInitialize(NifmServiceType_User);
            if (R_FAILED(status.result)) return status;
            initialized = true;
        }
        NifmRequestState state{};
        if (serviceIsActive(&request.s)) {
            status.result = nifmGetRequestState(&request, &state);
            if (reconnect && (R_FAILED(status.result) ||
                (state != NifmRequestState_Available && state != NifmRequestState_OnHold))) {
                nifmRequestClose(&request);
            }
        }
        if (!serviceIsActive(&request.s)) {
            status.result = nifmCreateRequest(&request, true);
            if (R_FAILED(status.result)) return status;
            status.result = nifmGetRequestState(&request, &state);
        }
        if (R_SUCCEEDED(status.result) && state != NifmRequestState_OnHold &&
            state != NifmRequestState_Available) {
            status.result = nifmRequestSubmit(&request);
        }
        // A local share needs an assigned LAN address. Internet confirmation
        // can fail on a console that can still reach its NAS.
        constexpr unsigned interval_ms = 125;
        constexpr unsigned budget_ms = 3000;
        for (;;) {
            u32 ip{};
            status.address = R_SUCCEEDED(nifmGetCurrentIpAddress(&ip)) && ip != 0;
            if (status.address || status.waited_ms == budget_ms) break;
            svcSleepThread(interval_ms * 1'000'000LL);
            status.waited_ms += interval_ms;
        }
        if (R_SUCCEEDED(status.result)) {
            status.result = nifmGetRequestState(&request, &state);
            if (R_SUCCEEDED(status.result)) {
                status.state = static_cast<int>(state);
                status.result = nifmGetResult(&request);
            }
        }
        return status;
    }
};
}
