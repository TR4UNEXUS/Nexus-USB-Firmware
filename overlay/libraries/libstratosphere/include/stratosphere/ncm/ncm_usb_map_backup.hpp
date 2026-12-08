/* Copyright (c) Atmosphere-NX contributors. SPDX-License-Identifier:
 * GPL-2.0-only */
#pragma once
#include <stratosphere.hpp>
namespace ams::ncm {
struct UsbRoutingBackupStatus {
  u32 magic, version, flags, last_result;
  u64 sequence, bytes;
};
static_assert(sizeof(UsbRoutingBackupStatus) == 32);
// Optional read-only command 65037. The original status/archive ABI is unchanged.
struct UsbRoutingBackupDiagnostic {
  u32 magic, version, stage, result, index, reserved;
  u64 expected, actual, attempts;
};
static_assert(sizeof(UsbRoutingBackupDiagnostic) == 48);
enum class UsbMapIssue : u32 {
    None, TitleMap, TitleContentMap, Locations, CountMismatch, MissingTitleRoute,
    EmptyMetaId, EmptyControlId, EmptyProgramId,
    MissingMetaLocation, MissingControlLocation, MissingProgramLocation
};
struct UsbMapFailure {
    UsbMapIssue reason{};
    u32 row{0xffffffff};
    u64 program_id{};
    u32 expected_count{}, actual_count{};
};
struct UsbRoutingBackupDetail { UsbRoutingBackupDiagnostic base; UsbMapFailure map; };
static_assert(sizeof(UsbRoutingBackupDetail) == 72 && offsetof(UsbRoutingBackupDetail, map) == 48);
Result QueryUsbRoutingBackupDiagnostic(UsbRoutingBackupDiagnostic *out);
Result QueryUsbRoutingBackupDetail(UsbRoutingBackupDetail *out);
void RecordUsbRoutingBackupPreflightFailure(u32 stage, Result result, u32 index=0xffffffff, UsbMapFailure map={});
// Private commands 65034 query, 65035 checkpoint, 65036 read. Restore is
// performed by Manager's existing checked journal/rollback workflow.
Result QueryUsbRoutingBackup(UsbRoutingBackupStatus *out);
Result ReadUsbRoutingBackup(void *out, size_t size, u64 sequence, u64 offset);
Result CheckpointUsbRoutingBackup();
Result CreateUsbRoutingBackup(); // serialized with NCM map mutations
void RequestUsbRoutingBackup();
void RunUsbRoutingBackupWorker(); // NCM's existing idle main thread
} // namespace ams::ncm
