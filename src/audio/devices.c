#define _GNU_SOURCE
#include "devices.h"
#include <alsa/asoundlib.h>
#include <dirent.h>
#include <limits.h>
#include <fcntl.h>
#include <linux/cdrom.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/ioctl.h>
#include <unistd.h>
static int card_has(const char *name, snd_pcm_stream_t dir)
{
    const char *c = strstr(name, "CARD="), *dv = strstr(name, "DEV=");
    if (!c) return 1;
    char card[64], ctlname[80];
    snprintf(card, sizeof card, "%.*s", (int)strcspn(c + 5, ",:"), c + 5);
    snprintf(ctlname, sizeof ctlname, "hw:CARD=%s", card);
    snd_ctl_t *ctl;
    if (snd_ctl_open(&ctl, ctlname, 0) < 0) return 0;
    snd_pcm_info_t *info;
    snd_pcm_info_alloca(&info);
    snd_pcm_info_set_device(info, dv ? (unsigned)atoi(dv + 4) : 0);
    snd_pcm_info_set_subdevice(info, 0);
    snd_pcm_info_set_stream(info, dir);
    int ok = snd_ctl_pcm_info(ctl, info) == 0;
    snd_ctl_close(ctl);
    return ok;
}
static void add_pcm(mm_device_list *l, const char *name, const char *desc)
{
    if (l->n >= MM_MAX_DEVICES) return;
    for (int i = 0; i < l->n; i++) if (!strcmp(l->dev[i].name, name)) return;
    mm_device *d = &l->dev[l->n++];
    snprintf(d->name, sizeof d->name, "%s", name);
    snprintf(d->desc, sizeof d->desc, "%s", desc && *desc ? desc : name);
    for (char *p = d->desc; *p; p++) if (*p == '\n') *p = ' ';
}
int mm_alsa_devices(mm_device_list *l)
{
    memset(l, 0, sizeof *l);
    add_pcm(l, "default", "Default sound output");
    void **hints = NULL;
    if (snd_device_name_hint(-1, "pcm", &hints) == 0) {
        for (void **h = hints; *h; h++) {
            char *name = snd_device_name_get_hint(*h, "NAME");
            char *desc = snd_device_name_get_hint(*h, "DESC");
            char *io = snd_device_name_get_hint(*h, "IOID");
            int ok = name && (!io || !strcmp(io, "Output")) &&
                     ((strstr(name, "CARD=") && strncmp(name, "surround", 8) && strncmp(name, "hw:", 3) &&
                       strncmp(name, "dmix", 4) && strncmp(name, "dsnoop", 6)) ||
                      !strcmp(name, "pulse") || !strcmp(name, "pipewire") || !strcmp(name, "jack"));
            if (ok && card_has(name, SND_PCM_STREAM_PLAYBACK)) add_pcm(l, name, desc);
            free(name); free(desc); free(io);
        }
        snd_device_name_free_hint(hints);
    }
    int card = -1;
    while (snd_card_next(&card) == 0 && card >= 0) {
        char *id = NULL, *lname = NULL, n[96];
        snd_card_get_name(card, &id);
        snd_card_get_longname(card, &lname);
        snd_ctl_t *ctl;
        char hw[32], cid[64] = "";
        snprintf(hw, sizeof hw, "hw:%d", card);
        if (snd_ctl_open(&ctl, hw, 0) == 0) {
            snd_ctl_card_info_t *ci;
            snd_ctl_card_info_alloca(&ci);
            if (snd_ctl_card_info(ctl, ci) == 0) snprintf(cid, sizeof cid, "%s", snd_ctl_card_info_get_id(ci));
            snd_ctl_close(ctl);
        }
        if (cid[0]) {
            snprintf(n, sizeof n, "plughw:CARD=%s,DEV=0", cid);
            if (!card_has(n, SND_PCM_STREAM_PLAYBACK)) { free(id); free(lname); continue; }
            char d[256];
            snprintf(d, sizeof d, "%s (direct)", id ? id : cid);
            add_pcm(l, n, d);
        }
        free(id); free(lname);
    }
    return l->n;
}
static int name_is(const char *a, const char *b)
{
    while (*a == ' ') a++;
    return !strncasecmp(a, b, strlen(b)) && (!a[strlen(b)] || a[strlen(b)] == ' ');
}
static int select_on_card(int card, const char *input)
{
    char hw[32];
    snprintf(hw, sizeof hw, "hw:%d", card);
    snd_mixer_t *mx;
    if (snd_mixer_open(&mx, 0) < 0) return -1;
    int r = -1;
    if (snd_mixer_attach(mx, hw) == 0 && snd_mixer_selem_register(mx, NULL, NULL) == 0 && snd_mixer_load(mx) == 0) {
        for (snd_mixer_elem_t *e = snd_mixer_first_elem(mx); e && r; e = snd_mixer_elem_next(e)) {
            if (!snd_mixer_selem_is_active(e) || !snd_mixer_selem_is_enum_capture(e)) continue;
            int n = snd_mixer_selem_get_enum_items(e);
            for (int i = 0; i < n && r; i++) {
                char it[64];
                if (snd_mixer_selem_get_enum_item_name(e, (unsigned)i, sizeof it, it) == 0 && name_is(it, input))
                    r = snd_mixer_selem_set_enum_item(e, SND_MIXER_SCHN_MONO, (unsigned)i) < 0 ? -1 : 0;
            }
        }
        for (snd_mixer_elem_t *e = snd_mixer_first_elem(mx); e && r; e = snd_mixer_elem_next(e))
            if (snd_mixer_selem_is_active(e) && snd_mixer_selem_has_capture_switch(e) && name_is(snd_mixer_selem_get_name(e), input))
                r = snd_mixer_selem_set_capture_switch_all(e, 1) < 0 ? -1 : 0;
    }
    snd_mixer_close(mx);
    return r;
}
int mm_alsa_select_input(const char *pcm, const char *input)
{
    const char *c = pcm ? strstr(pcm, "CARD=") : NULL;
    if (c) {
        char id[64];
        snprintf(id, sizeof id, "%.*s", (int)strcspn(c + 5, ",:"), c + 5);
        int card = snd_card_get_index(id);
        return card < 0 ? -1 : select_on_card(card, input);
    }
    int card = -1;
    while (snd_card_next(&card) == 0 && card >= 0)
        if (select_on_card(card, input) == 0) return 0;
    return -1;
}
int mm_alsa_capture_devices(mm_device_list *l)
{
    memset(l, 0, sizeof *l);
    add_pcm(l, "default", "Default sound input");
    void **hints = NULL;
    if (snd_device_name_hint(-1, "pcm", &hints) == 0) {
        for (void **h = hints; *h; h++) {
            char *name = snd_device_name_get_hint(*h, "NAME");
            char *desc = snd_device_name_get_hint(*h, "DESC");
            char *io = snd_device_name_get_hint(*h, "IOID");
            int ok = name && (!io || !strcmp(io, "Input")) &&
                     ((strstr(name, "CARD=") && strncmp(name, "surround", 8) && strncmp(name, "hw:", 3) &&
                       strncmp(name, "dmix", 4) && strncmp(name, "iec958", 6) && strncmp(name, "hdmi", 4)) ||
                      !strcmp(name, "pulse") || !strcmp(name, "pipewire") || !strcmp(name, "jack"));
            if (ok && card_has(name, SND_PCM_STREAM_CAPTURE)) add_pcm(l, name, desc);
            free(name); free(desc); free(io);
        }
        snd_device_name_free_hint(hints);
    }
    return l->n;
}
int mm_alsa_candidates(const char *preferred, char out[][128], int max)
{
    mm_device_list l;
    mm_alsa_devices(&l);
    int n = 0;
    if (preferred && *preferred && n < max) snprintf(out[n++], 128, "%s", preferred);
    const char *pref[] = { "default", "pipewire", "pulse", "default:", "sysdefault:", "front:", "plughw:" };
    for (size_t p = 0; p < sizeof pref / sizeof pref[0]; p++)
        for (int i = 0; i < l.n && n < max; i++) {
            const char *nm = l.dev[i].name;
            int whole = !strchr(pref[p], ':');
            if (whole ? strcmp(nm, pref[p]) != 0 : strncmp(nm, pref[p], strlen(pref[p])) != 0)
                continue;
            int dup = 0;
            for (int k = 0; k < n; k++) if (!strcmp(out[k], nm)) dup = 1;
            if (!dup) { strncpy(out[n], nm, 127); out[n][127] = 0; n++; }
        }
    return n;
}
static void sysfs_read(const char *path, char *buf, size_t n)
{
    buf[0] = 0;
    FILE *f = fopen(path, "r");
    if (!f) return;
    if (fgets(buf, (int)n, f)) {
        size_t k = strlen(buf);
        while (k && (buf[k - 1] == '\n' || buf[k - 1] == ' ')) buf[--k] = 0;
    }
    fclose(f);
}
static int srcmp(const void *a, const void *b)
{
    return atoi(((const mm_device *)a)->name + 7) - atoi(((const mm_device *)b)->name + 7);
}
int mm_cd_drives(mm_device_list *l)
{
    memset(l, 0, sizeof *l);
    DIR *d = opendir("/sys/class/block");
    struct dirent *de;
    while (d && (de = readdir(d))) {
        if (strncmp(de->d_name, "sr", 2) || l->n >= MM_MAX_DEVICES) continue;
        mm_device *dv = &l->dev[l->n++];
        char p[512], vendor[40], model[40];
        snprintf(dv->name, sizeof dv->name, "/dev/%.100s", de->d_name);
        snprintf(p, sizeof p, "/sys/class/block/%.100s/device/vendor", de->d_name); sysfs_read(p, vendor, sizeof vendor);
        snprintf(p, sizeof p, "/sys/class/block/%.100s/device/model", de->d_name); sysfs_read(p, model, sizeof model);
        char nm[128];
        memcpy(nm, dv->name, sizeof nm);
        if (vendor[0] || model[0]) snprintf(dv->desc, sizeof dv->desc, "%s - %s %s", nm, vendor, model);
        else memcpy(dv->desc, nm, sizeof nm);
    }
    if (d) closedir(d);
    for (int i = 0; l->n == 0 && i < 8; i++) {
        char nm[32];
        snprintf(nm, sizeof nm, "/dev/sr%d", i);
        if (access(nm, F_OK) == 0) {
            memcpy(l->dev[l->n].name, nm, sizeof nm);
            memcpy(l->dev[l->n].desc, nm, sizeof nm);
            l->n++;
        }
    }
    qsort(l->dev, (size_t)l->n, sizeof l->dev[0], srcmp);
    return l->n;
}
int mm_cd_disc_ready(const char *dev)
{
    int fd = open(dev, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) return 0;
    int ds = ioctl(fd, CDROM_DRIVE_STATUS, CDSL_CURRENT);
    close(fd);
    return ds == CDS_DISC_OK;
}
mm_disc_state mm_cd_state(const char *dev)
{
    int fd = open(dev, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) return access(dev, F_OK) ? MM_DISC_NO_DRIVE : MM_DISC_NO_ACCESS;
    mm_disc_state st = MM_DISC_ERROR;
    int ds = ioctl(fd, CDROM_DRIVE_STATUS, CDSL_CURRENT);
    if (ds == CDS_NO_DISC || ds == CDS_TRAY_OPEN) st = MM_DISC_EMPTY;
    else if (ds == CDS_DRIVE_NOT_READY) st = MM_DISC_NOT_READY;
    else if (ds == CDS_DISC_OK || ds < 0) {
        int dc = ioctl(fd, CDROM_DISC_STATUS, 0);
        st = dc == CDS_AUDIO || dc == CDS_MIXED ? MM_DISC_AUDIO
           : dc == CDS_NO_DISC ? MM_DISC_EMPTY
           : dc < 0 ? MM_DISC_ERROR : MM_DISC_DATA;
    }
    close(fd);
    return st;
}
const char *mm_disc_state_text(mm_disc_state s)
{
    switch (s) {
    case MM_DISC_NO_DRIVE: return "no such drive";
    case MM_DISC_NO_ACCESS: return "no permission to open the drive (is the user in the 'optical' group?)";
    case MM_DISC_EMPTY: return "no disc";
    case MM_DISC_NOT_READY: return "drive not ready";
    case MM_DISC_DATA: return "not an audio CD";
    case MM_DISC_AUDIO: return "audio CD";
    default: return "drive error";
    }
}
int mm_cd_default(char *out, size_t n, const char *saved)
{
    mm_device_list l;
    mm_cd_drives(&l);
    if (saved && *saved) {
        for (int i = 0; i < l.n; i++) if (!strcmp(l.dev[i].name, saved)) { snprintf(out, n, "%s", saved); return 0; }
    }
    for (int i = 0; i < l.n; i++) if (!strcmp(l.dev[i].name, "/dev/sr0")) { snprintf(out, n, "/dev/sr0"); return 0; }
    if (l.n) { snprintf(out, n, "%s", l.dev[0].name); return 0; }
    snprintf(out, n, "%s", saved && *saved ? saved : "/dev/sr0");
    return -1;
}
