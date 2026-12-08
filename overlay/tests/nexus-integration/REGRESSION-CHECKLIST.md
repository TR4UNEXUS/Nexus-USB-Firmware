# Nexus firmware and HATS regression checklist

Use one copy of the results per build. Record the edition, full ZIP SHA-256, console model, HOS version, boot entry, storage connection and tester. Use **Pass**, **Fail** or **Pending** for each case. A new binary or boot configuration needs a new result. Keep the previous record.

## Before changing a working feature

- Record the issue, reproduction steps, expected result and last known working comparison. For NX2 issues #39 and #38 the reported rollback is RF3. Record whether the comparison used the same console, card, drive and game update.
- List the components the fix needs to change and why. If an unrelated file or binary changes, stop packaging and inspect the difference. Approve an intentional change by documenting its reason and adding a regression case.
- Keep the last console-tested pack available while testing its successor. Record host tests and console tests separately. Link the relevant logs when a case fails.

## PC build and pack checks

| Check | Evidence required |
| --- | --- |
| Firmware provenance | Pinned donor and source hashes, successful cross-build, KIP and linked ELF match. |
| All three editions | Check every archived file against the donor and the permitted changes. Both standard editions use the same package3. Only themed HOC carries the purple artwork. |
| Boot routes | Inspect both CFW profiles and the stock profile. NX2 loads the embedded USB service once. Verify separate Loader, correct HOC choice and all active boot paths. |
| Independent tools | Match bundled Manager NRO and NSP to their verification receipt. Check overlay 1.3.3, colour assets, notification sound and settings. Compare all other pack files to the donor. |
| Sleep and eject | Run power, transport, wake-key, retained-handle, eject ownership and notification fixtures. |
| USB content | Run normal SD registration, USB map backup, compressed reads, package reader and independent Loader fixtures. Exercise game-mount allocation failure with and without spare cache space. |
| HOME and diagnostics | Run Album override and AM routing fixtures. Check ERPT defaults, opt-in, attachment cleanup and error propagation. Compare all runtime modules, including fatal and creport. |

The NX2 packager runs the host gate and writes the ZIP fingerprints and results to `NX2-regression-results.json` next to the three packs.

## Switch checks before marking a candidate hardware-tested

| ID | Test | Pass when |
| --- | --- | --- |
| BOOT | Boot each edition through Hekate. Cover sysMMC, RAW emuMMC and file emuMMC. Include both emuMMC layouts on the themed pack. | Each reaches HOME. The themed package shows the purple splash and proceeds beyond the Nintendo wordmark. |
| WAKE-39 | On the affected model where available, perform ten HOME sleep/wake cycles each with no USB drive, a connected idle drive, and after safe eject. Include a longer sleep and record its duration. | HOME responds on every wake and a new game starts. Record any fatal, AM result or black screen. |
| WAKE-GAME | Sleep during a USB game with an update. Wake on the same drive and load a new area. Repeat with an SD game. | Both resume and read new data. No freeze or corruption prompt. |
| LAUNCH-38 | On Standard No-HOC first, start and close at least six different updated USB games without rebooting. Return to the first title and play. Repeat the sequence. | Every launch reaches gameplay. Check the loader trace for stage 206 and `0x001A1A02` on any failure. |
| EJECT | Try eject with a USB game open, then close it, wait for pending writes, eject from the overlay, reconnect and relaunch. | Busy while in use, safe indication at idle, coloured notification, then a working relaunch. |
| ROUTE | With USB connected, install to SD and NAND, then explicitly select USB. Open an existing USB game with an update and DLC and a Direct NSP linked game. | Only the chosen destination changes. Library entries, save progress and linked content work after restarting. |
| COMPAT | Open Album, check the configured HOME replacement on a test setup, and boot with the supported HOC and SaltyNX configurations, recording their versions. | The expected menu opens and the same previously working titles launch. |
| REPORT | On a test console, trigger the same benign error applet with default reporting and with ERPT discard enabled after restarting. Re-enable reporting and repeat. | New local ERPT file with default and restored settings, none for the suppressed attempt. Previously saved reports remain accessible. |

A failed case stays open with the exact build fingerprint and logs. A console pass recorded for a different edition or a previous USB build is useful history and does not close that case.
