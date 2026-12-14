"""Apply the narrow dispatch change to a clean 2.1.4 export, never a working checkout."""
import difflib, hashlib, sys, shutil
from pathlib import Path
here=Path(__file__).resolve().parent
source=Path(sys.argv[1])/'saltysd_proc/source'
path=source/'main.c'
original=path.read_text()
def once(text, before, after):
    assert text.count(before)==1, before
    return text.replace(before,after)
code=once(original,'#include "hijack.h"', '#include "hijack.h"\n#include "games_only.h"')
code=once(code, ': got SD card.', ': NX5 Games Only. Got SD card.')
# A snapshot must be complete to make any decision. Avoid carrying over an
# invalid count or using a stale entry after the application exits.
begin=code.index('    u64* pids = malloc(')
end=code.index('        // If someone is waiting', begin)
replacement="""    static u64 pids[0x200];
    u64 highest = 0;
    bool seeded = false;
    while (1)
    {
        s32 count = 0;
        const Result listed = svcGetProcessList(&count, pids, 0x200);
        if (R_SUCCEEDED(listed) && count > 0 && count <= 0x200) {
            const u64 previous = highest;
            bool still_running = false;
            for (s32 i = 0; i < count; ++i) {
                if (pids[i] > highest) highest = pids[i];
                if (lastAppPID != -1 && pids[i] == (u64)lastAppPID) still_running = true;
            }
            if (lastAppPID != -1) {
                if (!still_running) {
                    cleanAppData();
                } else {
                    if (!nx_fps) updateNxFpsPointer();
                    if (!cheatCheck) checkIfDmntChtNeedsToBeActive();
                    updateRefreshRateForApp();
                }
            }
            updateRefreshRate();
            // Ignore existing processes on startup. Applets and other programs
            // cannot become a second target while a game is still running.
            if (seeded && highest != previous && lastAppPID == -1 && nx_games_only(highest)) {
                hijack_pid(highest);
            }
            seeded = true;
        }

"""
code=code[:begin]+replacement+code[end:]
code=once(code,'    free(pids);','')
path.write_text(code)
for file in ['games_only.h','games_only_ids.inc']:
    shutil.copyfile(here/file,source/file)
(here/'main.patch').write_text(''.join(difflib.unified_diff(original.splitlines(True),code.splitlines(True),fromfile='a/saltysd_proc/source/main.c',tofile='b/saltysd_proc/source/main.c')))
print('Filtered dispatch',hashlib.sha256(path.read_bytes()).hexdigest())
