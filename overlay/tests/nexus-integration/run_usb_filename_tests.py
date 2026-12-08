"""Exercise the firmware's FatFs Unicode conversion on isolated in-memory drives."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import re
source = Path(__file__).resolve().parents[2] / "libraries/libstratosphere/usb_fatfs"
with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    for name in ("ff.c", "ff.h", "ffconf.h", "diskio.h", "ffunicode.c"):
        shutil.copyfile(source/name, root/name)
    config=(root/"ffconf.h").read_text()
    assert re.search(r"#define FF_LFN_UNICODE\s+2\b", config)
    config,count=re.subn(r"(#define FF_USE_MKFS\s+)0\b",r"\g<1>1",config)
    assert count==1
    (root/"ffconf.h").write_text(config)
    (root/"test.c").write_text(r'''
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ff.h"
#include "diskio.h"
#define SECTORS 262144
static BYTE *disk;
void *ff_memalloc(UINT n){return malloc(n);}
void ff_memfree(void *p){free(p);}
DSTATUS disk_initialize(BYTE drive){return drive!=0;}
DSTATUS disk_status(BYTE drive){return drive!=0;}
DRESULT disk_read(BYTE drive,BYTE *out,LBA_t start,UINT count){
    if(drive||start>=SECTORS||count>SECTORS-start)return RES_PARERR;
    memcpy(out,disk+start*512,(size_t)count*512);return RES_OK;
}
DRESULT disk_write(BYTE drive,const BYTE *in,LBA_t start,UINT count){
    if(drive||start>=SECTORS||count>SECTORS-start)return RES_PARERR;
    memcpy(disk+start*512,in,(size_t)count*512);return RES_OK;
}
DRESULT disk_ioctl(BYTE drive,BYTE cmd,void *out){
    if(drive)return RES_PARERR;
    switch(cmd){
    case CTRL_SYNC:return RES_OK;
    case GET_SECTOR_COUNT:*(LBA_t*)out=SECTORS;return RES_OK;
    case GET_SECTOR_SIZE:*(WORD*)out=512;return RES_OK;
    case GET_BLOCK_SIZE:*(DWORD*)out=1;return RES_OK;
    default:return RES_PARERR;
    }
}
void check(int format){
    disk=calloc(SECTORS,512);assert(disk);
    BYTE work[8192];MKFS_PARM opts={.fmt=format|FM_SFD,.au_size=512};
    if(format==FM_EXFAT)opts.au_size=32768;
    assert(f_mkfs("",&opts,work,sizeof(work))==FR_OK);
    FATFS fs;assert(f_mount(&fs,"",1)==FR_OK);
    assert(fs.fs_type==(format==FM_EXFAT?FS_EXFAT:FS_FAT32));
    const char *dir="/Games/Pokémon™ @ Home®",*name="Café™ @ 東京® & Friends.nsp";
    char path[256];snprintf(path,sizeof(path),"%s/%s",dir,name);
    assert(f_mkdir("/Games")==FR_OK);assert(f_mkdir(dir)==FR_OK);
    FIL file;UINT count;assert(f_open(&file,path,FA_WRITE|FA_CREATE_NEW)==FR_OK);
    assert(f_write(&file,"game",4,&count)==FR_OK&&count==4);assert(f_close(&file)==FR_OK);
    assert(f_mount(NULL,"",0)==FR_OK);assert(f_mount(&fs,"",1)==FR_OK);
    DIR d;FILINFO info;assert(f_opendir(&d,dir)==FR_OK);
    assert(f_readdir(&d,&info)==FR_OK&&!strcmp(info.fname,name));assert(f_closedir(&d)==FR_OK);
    char value[4];assert(f_stat(path,&info)==FR_OK&&info.fsize==4);
    assert(f_open(&file,path,FA_READ)==FR_OK&&f_read(&file,value,4,&count)==FR_OK&&count==4&&!memcmp(value,"game",4));
    assert(f_close(&file)==FR_OK);assert(f_mount(NULL,"",0)==FR_OK);free(disk);
}
int main(void){check(FM_FAT32);check(FM_EXFAT);puts("FAT32 and exFAT: exact UTF-8 paths survived create, remount, enumerate and read.");}
''',encoding="utf-8")
    subprocess.run(["cc","-std=c11","-O2","test.c","ff.c","ffunicode.c","-o","test"],cwd=root,check=True)
    subprocess.run([str(root/"test")],cwd=root,check=True)
