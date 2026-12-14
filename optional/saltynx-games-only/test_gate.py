"""Run the exact launch filter and main loop fragment with offline metadata fixtures."""
from pathlib import Path
import sys, tempfile, subprocess
source=Path(sys.argv[1])/'saltysd_proc/source'
code=(source/'main.c').read_text()
assert code.count('hijack_pid(')==1 and '&& nx_games_only(highest)' in code
loop=code[code.index('    static u64 pids[0x200];'):code.index('        // If someone is waiting')]
# One call to step represents one iteration of the same running process.
# Keep the loop's two enclosing locals alive between test calls.
loop = loop.replace("    u64 highest = 0;", "    static u64 highest = 0;").replace("    bool seeded = false;", "    static bool seeded = false;")
harness=r"""
#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <stdio.h>
typedef uint64_t u64;
typedef int32_t s32;
typedef int Result;
typedef struct { u64 program_id; uint8_t storageID; } NcmProgramLocation;
enum { NcmStorageId_GameCard=2, NcmStorageId_BuiltInUser=4, NcmStorageId_SdCard=5 };
#define R_SUCCEEDED(x) ((x)==0)
#define R_FAILED(x) ((x)!=0)
static int err=0, opened=0, infos=0, pidsRead=0;
static u64 app=0, title=0, flags=0;
static int storage=5;
static int pmdmntInitialize(void){ if(err==1)return 11; ++opened; return 0; }
static void pmdmntExit(void){ --opened; }
static int pmdmntGetApplicationProcessId(u64 *id){assert(opened==1);++pidsRead; *id=app; return err==2;}
static int pminfoInitialize(void){ if(err==3)return 22; ++opened; return 0; }
static void pminfoExit(void){ --opened; }
static int pminfoGetServiceSession(void){return opened;}
static int fixture(int session,int command,u64 pid,void *buffer){
    assert(session==1 && command==65002 && pid==app);
    ++infos;
    unsigned char *b=buffer;
    memcpy(b,&title,8); b[8]=storage; memcpy(b+24,&flags,8);
    return err==4;
}
#define serviceDispatchInOut(s,c,id,out) fixture((s),(c),(id),&(out))
#include "games_only.h"
static const u64 game=0x0100152000022000ULL;
static const u64 keyboard=0x0100000000001008ULL;
static int64_t lastAppPID=-1;
static int cleanups,approved,displays,updates,nx_fps,cheatCheck;
static int num_ids, list_error;
static u64 snapshot[8];
static int svcGetProcessList(s32 *count,u64 *list,int size){
    assert(size==512); *count=num_ids;
    if(num_ids>0 && num_ids<=8) memcpy(list,snapshot,num_ids*sizeof(u64));
    return list_error;
}
static void updateNxFpsPointer(void){}
static void checkIfDmntChtNeedsToBeActive(void){}
static void updateRefreshRateForApp(void){updates++;}
static void updateRefreshRate(void){displays++;}
static void cleanAppData(void){++cleanups;lastAppPID=-1;}
static void hijack_pid(u64 id){assert(id==app && id>128 && !(flags&1) && title==game);approved++;lastAppPID=id;}
static void step(void) {
""" + loop + r"""
    break;
    }
    assert(!opened);
}
static void expect(bool want) {
    assert(nx_games_only(app)==want);
    assert(opened==0);
}
int main(void){
    const size_t n=sizeof(nx_game_ids)/sizeof(nx_game_ids[0]);
    assert(n==9703);
    for(size_t i=0;i<n;i++){
        title=nx_game_ids[i]; app=666;
        assert(i==0||nx_game_ids[i-1]<title);
        assert(!(title&8191));
        flags=0; expect(true); flags=1; expect(false);
        flags=7; expect(false); flags=4; expect(true);
        assert(!nx_known_game(title+0x800)); assert(!nx_known_game(title+0x1001));
    }
    printf("%zu IDs, title override, updates and DLC passed\n",n);
    flags=0; title=game; app=141;
    for (int i=0;i<=7;i++){storage=i;expect(i==2 || i==4 || i==5);}
    storage=5;
    for (int i=1;i<=4;i++){err=i;expect(false);}
    err=0;
    assert(!nx_games_only(142) && !opened);
    u64 rejected[]={keyboard,0x0100000000001000ULL,0x010000000000100DULL,0x05004e584d470000ULL,
      0x05D01B863E16C000ULL,0x05663c8180293000ULL,0x01A3C9F4B2DE0000ULL,0x0100FFFFFFFE0000ULL,
      0x01004E5848490000ULL,0x0100F0F0A1B20000ULL,0x01003A400C3DA000ULL,0x0100C090153B4000ULL,0ULL};
    for (size_t i=0;i<sizeof(rejected)/sizeof(rejected[0]);i++){title=rejected[i];expect(false);}
    title=0x010090C022978002ULL;expect(true);
    title=0x010090C022978003ULL;expect(true);
    printf("Applets, utilities, unlisted IDs, storage, collection programs and lookup failures passed\n");
    // Start with no new launch. An applet alone has no application PID.
    num_ids=2; snapshot[0]=34; snapshot[1]=138; app=0; step(); int old=infos;
    snapshot[1]=139;step();assert(infos==old&&!approved);
    // R override, then the keyboard over it, do not approve a host title.
    title=game;flags=1;app=140;snapshot[1]=140;step();
    num_ids=3;snapshot[2]=141;step();assert(!approved && lastAppPID==-1);
    // Real game after exiting the homebrew app.
    flags=0;app=142;snapshot[0]=142;snapshot[1]=35;num_ids=2;step();
    assert(approved==1&&lastAppPID==142);
    num_ids=3;snapshot[2]=143;step();assert(approved==1&&lastAppPID==142);
    // Bad, incomplete or empty snapshots never trigger cleanup or dispatch.
    list_error=1;num_ids=1;step();list_error=0;num_ids=513;step();num_ids=0;step();
    assert(cleanups==0 && approved==1);
    num_ids=1;snapshot[0]=34;app=0;step();assert(cleanups==1 && lastAppPID==-1);
    num_ids=2;snapshot[1]=144;app=144;title=keyboard;step();assert(approved==1);
    title=game;app=145;snapshot[1]=145;step();step();assert(approved==2 && lastAppPID==145);
    assert(opened==0&&updates==2);
    printf("Main loop: startup, keyboard, R, game, applet over game, exit and second game passed\n");
    return 0;
}
"""
with tempfile.TemporaryDirectory() as td:
    f=Path(td)/"run.c"; f.write_text(harness)
    subprocess.run(["cc","-I",str(source),"-std=c11","-O1","-Wall","-Wextra","-Werror","-fsanitize=undefined","-fno-sanitize-recover=all",str(f),"-o",str(f.with_suffix(""))],check=True)
    subprocess.run([str(f.with_suffix(""))],check=True)
