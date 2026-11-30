#define _POSIX_C_SOURCE 200809L
#include "diag_link.h"
#include "gauge_coexistence.h"
#include "gauge_core.h"
#include "fuel_frame.h"
#include <poll.h>
#include <stdlib.h>
#include <string.h>

/* Tank level: standard OBD-II mode 01 PID 2F, one byte raw*100/255 percent. */
static int read_level(struct diag_link *link, double *out) {
    static const unsigned char req[]={1,0x2f,0}, pre[]={0x41,0x2f,0};
    unsigned char reply[16];
    unsigned negative;
    const int n=diag_link_request(link,0x12,req,2,pre,2,reply,sizeof reply,450,&negative);
    if (n<0) return n;
    if ((unsigned)n<=2) return 0;
    return bd_decode_obd(0x2f,reply+2,n-2,out);
}

/* Active ethanol, DME-filtered (the value the dash and BM3 show, distinct from the raw
 * ECA sensor). Primary: BM3-confirmed DME RAM cell 0x60038096 via UDS ReadMemoryByAddress
 * (23 14 <addr4> 01), one byte = percent. Fallback: MHD/MG1 monitor 2C 88 01, byte 17 of a
 * 38-byte reply. Both read-only; BM3 polls the 0x23 read in the default session while driving.
 * 0x60038096 is specific to the current CustomROM; re-confirm if the tune changes. */
static int read_ethanol(struct diag_link *link, double *out) {
    static const unsigned char req_mem[]={0x23,0x14,0x60,0x03,0x80,0x96,0x01}, pre_mem[]={0x63};
    static const unsigned char req_mon[]={0x2c,0x88,0x01}, pre_mon[]={0x6c,0x88};
    unsigned char reply[40];
    unsigned negative;
    /* On HSFZ a transient primary failure returns -1 (no -3), so fall through to the
     * monitor rather than dropping the link; only a fallback -1 means the link is gone. */
    int n=diag_link_request(link,0x12,req_mem,sizeof req_mem,pre_mem,sizeof pre_mem,reply,sizeof reply,450,&negative);
    if (n>=2 && reply[1]<=100) { *out=reply[1]; return 1; }
    n=diag_link_request(link,0x12,req_mon,sizeof req_mon,pre_mon,sizeof pre_mon,reply,sizeof reply,450,&negative);
    if (n==-1) return -1;
    if (n==38 && reply[17]<=100) { *out=reply[17]; return 1; }
    return 0;
}

int main(int argc, char **argv) {
    struct diag_link_cfg cfg={0,6801,DIAG_AUTO,DIAG_LOOP,"fueldeck",1};
    struct diag_link link;
    unsigned cycles=0, count=0, next=0;
    for (int i=1;i<argc;++i) {
        if (!strcmp(argv[i],"--host") && i+1<argc && !cfg.host) cfg.host=argv[++i];
        else if ((!strcmp(argv[i],"--port") || !strcmp(argv[i],"--cycles")) && i+1<argc) {
            const int port=!strcmp(argv[i],"--port");
            char *end;
            unsigned long value=strtoul(argv[++i],&end,10);
            if (*end || !value || value>(port ? 65535u : 1000u)) return 2;
            if (port) cfg.port=(unsigned)value;
            else cycles=(unsigned)value;
        } else return 2;
    }
    if (native_android_auto_installed()) cfg.transport=DIAG_HSFZ;
    const pid_t parent=getppid();
    const int socket_fd=gauge_bind(FUEL_ACTIVE_PORT);
    if (socket_fd<0 || parent<=1) return 1;
    const struct sockaddr_in peer=gauge_local_address(FUEL_PORT);
    struct fuel_frame frame;
    memset(&frame,0,sizeof frame);
    diag_link_signals();
    diag_link_init(&link,&cfg);
    while (diag_running && getppid()==parent && (!cycles || count<cycles)) {
        if (diag_link_up(&link)) {
            diag_link_tick(&link);
            for (unsigned reads=0;reads<FUEL_COUNT && diag_running;++reads) {
                const unsigned signal=next;
                next=(next+1)%FUEL_COUNT;
                const int status=signal==FUEL_LEVEL
                    ? read_level(&link,&frame.value[signal])
                    : read_ethanol(&link,&frame.value[signal]);
                frame.sample[signal]=status==1 ? bd_mono_ms() : 0;
                if (status==-1) {
                    diag_link_drop(&link);
                    if (diag_link_lost(&link)) diag_running=0;
                    break;
                }
                if (diag_link_should_yield(&link,bd_mono_ms())) break;
            }
        }
        (void)sendto(socket_fd,&frame,sizeof frame,0,(const struct sockaddr*)&peer,sizeof peer);
        ++count;
        if (diag_running && !diag_link_on_most(&link)) diag_link_drop(&link);
        if (diag_running && (!cycles || count<cycles)) poll(0,0,1000);
    }
    diag_link_close(&link);
    close(socket_fd);
    return 0;
}
