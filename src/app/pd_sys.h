#ifndef MMJB_PD_SYS_H
#define MMJB_PD_SYS_H
#include <stddef.h>
typedef struct {
    int vid, pid, bus, dev;
    char serial[64];
    char product[64];
    char node[64];
    char sysname[64];
    int access;
} mm_pd_usbdev;
int mm_pd_sys_blockdev(const char *devnode, int *vid, int *pid, int *fw_vendor);
int mm_pd_sys_usb(int vid, const int *pids, int n, mm_pd_usbdev *out, int max);
#endif
