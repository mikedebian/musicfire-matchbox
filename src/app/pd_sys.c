#define _GNU_SOURCE
#include "pd_sys.h"
#include <dirent.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
static int read_small(const char *path, char *buf, size_t n)
{
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return -1;
    ssize_t r = read(fd, buf, n - 1);
    close(fd);
    if (r < 0) return -1;
    buf[r] = 0;
    while (r > 0 && (buf[r - 1] == '\n' || buf[r - 1] == ' ')) buf[--r] = 0;
    return 0;
}
static int read_hex(const char *dir, const char *name, int *v)
{
    char p[PATH_MAX + 64], b[32];
    snprintf(p, sizeof p, "%s/%s", dir, name);
    if (read_small(p, b, sizeof b)) return -1;
    char *e;
    long x = strtol(b, &e, 16);
    if (e == b) return -1;
    *v = (int)x;
    return 0;
}
int mm_pd_sys_blockdev(const char *devnode, int *vid, int *pid, int *fw_vendor)
{
    if (!devnode || strncmp(devnode, "/dev/", 5)) return 0;
    char dev[PATH_MAX], cls[PATH_MAX + 32], real[PATH_MAX];
    if (!realpath(devnode, dev)) snprintf(dev, sizeof dev, "%s", devnode);
    const char *b = strrchr(dev, '/');
    if (!b || !b[1]) return 0;
    snprintf(cls, sizeof cls, "/sys/class/block/%s", b + 1);
    if (!realpath(cls, real)) return 0;
    for (char *s = strrchr(real, '/'); s && s > real; s = strrchr(real, '/')) {
        *s = 0;
        if (!strcmp(real, "/sys/devices") || strlen(real) < 5) break;
        int v, p;
        if (!read_hex(real, "idVendor", &v) && !read_hex(real, "idProduct", &p)) { *vid = v; *pid = p; return 1; }
        const char *leaf = strrchr(real, '/');
        if (leaf && !strncmp(leaf, "/fw", 3) && !strchr(leaf, '.') && !read_hex(real, "vendor", &v)) { *fw_vendor = v; return 2; }
    }
    return 0;
}
static int cmp_dev(const void *a, const void *b)
{
    return strcmp(((const mm_pd_usbdev *)a)->sysname, ((const mm_pd_usbdev *)b)->sysname);
}
int mm_pd_sys_usb(int vid, const int *pids, int n, mm_pd_usbdev *out, int max)
{
    DIR *d = opendir("/sys/bus/usb/devices");
    if (!d) return 0;
    int k = 0;
    struct dirent *e;
    while (k < max && (e = readdir(d))) {
        if (e->d_name[0] == '.' || strchr(e->d_name, ':')) continue;
        char dir[PATH_MAX];
        snprintf(dir, sizeof dir, "/sys/bus/usb/devices/%s", e->d_name);
        int v, p, bus = 0, dn = 0;
        if (read_hex(dir, "idVendor", &v) || read_hex(dir, "idProduct", &p) || v != vid) continue;
        int want = 0;
        for (int i = 0; i < n; i++) if (pids[i] == p) want = 1;
        if (!want) continue;
        char pth[PATH_MAX + 32], b[64];
        snprintf(pth, sizeof pth, "%s/busnum", dir);
        if (!read_small(pth, b, sizeof b)) bus = atoi(b);
        snprintf(pth, sizeof pth, "%s/devnum", dir);
        if (!read_small(pth, b, sizeof b)) dn = atoi(b);
        mm_pd_usbdev *u = &out[k++];
        memset(u, 0, sizeof *u);
        u->vid = v; u->pid = p; u->bus = bus; u->dev = dn;
        snprintf(u->sysname, sizeof u->sysname, "%.63s", e->d_name);
        snprintf(pth, sizeof pth, "%s/serial", dir);
        if (read_small(pth, u->serial, sizeof u->serial)) u->serial[0] = 0;
        snprintf(pth, sizeof pth, "%s/product", dir);
        if (read_small(pth, u->product, sizeof u->product)) u->product[0] = 0;
        snprintf(u->node, sizeof u->node, "/dev/bus/usb/%03d/%03d", bus, dn);
        u->access = access(u->node, R_OK | W_OK) == 0;
    }
    closedir(d);
    qsort(out, (size_t)k, sizeof *out, cmp_dev);
    return k;
}
