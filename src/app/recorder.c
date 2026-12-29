#define _GNU_SOURCE
#include "recorder.h"
#include "modal.h"
#include "options.h"
#include "settings.h"
#include "../audio/chime.h"
#include "../cd/cdspeed.h"
#include "mbz.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
void mm_rec_done_sound(void)
{
    char p[1100];
    int k = mm_chime_done_path(p, sizeof p, MM_REC_CFG_DIR);
    if (k >= 0) mm_chime_play(p, mm_options_sound_device());
}
struct mm_recorder {
    mm_recwnd view;
    mm_cdmon *mon;
    mm_recorder_cb cb;
    int gen;
    mm_cd_disc disc;
    mm_ripper *rip;
    mm_rip_cfg cfg;
    int cur, done, failed, all_sel;
    double start_at, stop_at;
    char qual[64];
    int line;
    int line_base;
};
int mm_rec_source(void)
{
    const char *s = mm_settings_get_str("Hardware", "RecordSource");
    if (!s || !*s) return MM_SRC_CD;
    if (!strcmp(s, "Line In")) return MM_SRC_LINE;
    if (!strcmp(s, "Mic In")) return MM_SRC_MIC;
    if (!strcmp(s, "System Mixer")) return MM_SRC_MIXER;
    return MM_SRC_CD;
}
#define LINE_PLACEHOLDER "Edit track name here before beginning"
int mm_rec_bandwidth_hz(int let_encoder, int khz)
{
    if (let_encoder) return 0;
    if (khz < 4) khz = 4;
    if (khz > 22) khz = 22;
    return khz * 1000;
}
void mm_rec_enc_text(const mm_enc_opts *e, char *out, size_t n)
{
    switch (e->fmt) {
    case MM_ENC_WAV: snprintf(out, n, "WAV"); break;
    case MM_ENC_FLAC: snprintf(out, n, "FLAC level %d", e->flac_level); break;
    case MM_ENC_OGG: snprintf(out, n, "Ogg Vorbis q%d", e->vorbis_q); break;
    case MM_ENC_OPUS: snprintf(out, n, "Opus %dk", e->kbps); break;
    case MM_ENC_WMA: snprintf(out, n, "WMA %dk", e->kbps); break;
    default:
        if (e->vbr) snprintf(out, n, "MP3 VBR %d%%", e->quality);
        else snprintf(out, n, "MP3 %dk%s", e->kbps, e->hq ? " HQ" : "");
    }
}
void mm_rec_quality_text(const mm_rip_cfg *c, char *out, size_t n) { mm_rec_enc_text(&c->enc, out, n); }
void mm_rec_config(mm_rip_cfg *c, const char *dev)
{
    memset(c, 0, sizeof *c);
    snprintf(c->dev, sizeof c->dev, "%s", dev ? dev : "");
    static const struct { int id, type, kbps; } radios[] = {
        { 1122, 2, 160 }, { 1123, 2, 128 }, { 1246, 3, 128 }, { 1124, 1, 0 }, { 1125, 2, 96 },
        { 1247, 3, 96 }, { 1127, 2, 64 }, { 1248, 3, 64 }, { 1129, -1, 0 }, { 1130, -2, 0 }, { 1131, -3, 0 } };
    int type = 2, kbps = 128, hq = 0;
    for (size_t i = 0; i < sizeof radios / sizeof radios[0]; i++)
        if (mm_opt_int(148, radios[i].id)) { type = radios[i].type; kbps = radios[i].kbps; hq = radios[i].id == 1122; break; }
    c->enc.hq = hq;
    c->enc.quality = mm_opt_int(148, 1165);
    if (type == -1) { type = 2; c->enc.vbr = 1; }
    else if (type == -2) { type = 2; int i = mm_opt_int(148, 1166); kbps = mm_rec_mp3_kbps[i < 0 ? 0 : i > 18 ? 18 : i]; }
    else if (type == -3) { type = 3; int i = mm_opt_int(148, 1167); kbps = mm_rec_wma_kbps[i < 0 ? 0 : i > 17 ? 17 : i]; }
    c->enc.fmt = type == 1 ? MM_ENC_WAV : type == 3 ? MM_ENC_WMA : MM_ENC_MP3;
    c->enc.kbps = kbps;
    c->enc.flac_level = mm_opt_int(148, 9145);
    if (mm_opt_int(148, 9141)) { c->enc.fmt = MM_ENC_OGG; c->enc.vbr = 1; c->enc.vorbis_q = mm_opt_int(148, 9142); }
    else if (mm_opt_int(148, 9144)) { c->enc.fmt = MM_ENC_FLAC; c->enc.vbr = 0; }
    else if (mm_opt_int(148, 9146)) {
        int i = mm_opt_int(148, 9147);
        c->enc.fmt = MM_ENC_OPUS; c->enc.vbr = 0; c->enc.kbps = mm_rec_opus_kbps[i < 0 ? 0 : i > 13 ? 13 : i];
    }
    c->paranoia = mm_opt_int(148, 1092) && mm_opt_int(148, 1110);
    const char *cr = mm_settings_get_str("CreativeDac", "Env_Audio_Installed");
    c->analog = mm_opt_int(148, 1094) || mm_opt_int(148, 1095);
    snprintf(c->analog_input, sizeof c->analog_input, "%s",
             mm_opt_int(148, 1095) ? "CD Digital" : cr && atoi(cr) ? "What U Hear" : "CD");
    c->speed = mm_cd_speed_of_index(mm_opt_int(125, 1116));
    c->fade_in_s = mm_opt_int(125, 1014);
    c->fade_out_s = mm_opt_int(125, 1017);
    c->offset_s = mm_opt_int(125, 1023);
    c->normalize_pct = mm_opt_int(125, 1020);
    if (c->normalize_pct > 100) c->normalize_pct = 100;
    c->retries = 0;
    c->enc.mono = mm_opt_int(125, 1114) == 0;
    c->enc.mp3_level = mm_opt_int(148, 1094) ? 0 : mm_opt_int(125, 1118);
    c->source = mm_rec_source();
    const char *cap = mm_settings_get_str("Hardware", "CaptureDevice");
    snprintf(c->capture, sizeof c->capture, "%s", cap && *cap ? cap : "default");
    c->asd = mm_opt_int(125, 1331);
    c->asd_gap_ms = mm_opt_get(125, 1329) ? mm_opt_int(125, 1329) : 2000;
    c->asd_level = mm_opt_get(125, 1330) ? mm_opt_int(125, 1330) : 10;
    c->enc.lowpass_hz = mm_rec_bandwidth_hz(mm_opt_int(125, 1561), mm_opt_int(125, 1562));
    const char *v;
    if ((v = mm_opt_get(150, 1254))) snprintf(c->wm_title, sizeof c->wm_title, "%s", v);
    if ((v = mm_opt_get(150, 1011))) snprintf(c->wm_author, sizeof c->wm_author, "%s", v);
    if ((v = mm_opt_get(150, 1012))) snprintf(c->wm_desc, sizeof c->wm_desc, "%s", v);
    if ((v = mm_opt_get(150, 1013))) snprintf(c->wm_rating, sizeof c->wm_rating, "%s", v);
    if ((v = mm_opt_get(150, 1014))) snprintf(c->wm_copyright, sizeof c->wm_copyright, "%s", v);
    c->clip = mm_opt_int(148, 1219);
    c->clip_start_s = mm_opt_int(148, 1118);
    c->clip_len_s = mm_opt_int(148, 1120);
    mm_rec_naming(&c->naming);
}
#include <time.h>
static double mono_now(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (double)ts.tv_sec + ts.tv_nsec / 1e9; }
static double parse_when(const char *s)
{
    time_t now = time(NULL);
    struct tm tm = *localtime(&now);
    int mo, d, y, h, mi, sec;
    if (sscanf(s, "%d/%d/%d %d:%d:%d", &mo, &d, &y, &h, &mi, &sec) == 6) {
        tm.tm_mon = mo - 1; tm.tm_mday = d; tm.tm_year = y - 1900; tm.tm_hour = h; tm.tm_min = mi; tm.tm_sec = sec;
    } else if (sscanf(s, "%d:%d:%d", &h, &mi, &sec) == 3) { tm.tm_hour = h; tm.tm_min = mi; tm.tm_sec = sec; }
    else if (sscanf(s, "%d", &sec) == 1) tm.tm_sec = sec;
    else return -1;
    tm.tm_isdst = -1;
    double dt = difftime(mktime(&tm), now);
    if (dt < 0 && !strchr(s, '/')) dt += 86400;
    return dt;
}
static int begin(mm_recorder *r);
int mm_recorder_tick(mm_recorder *r)
{
    double t = mono_now();
    if (r->start_at > 0 && t >= r->start_at) { r->start_at = 0; return begin(r) | 1; }
    if (r->stop_at > 0 && r->rip && t >= r->stop_at) { r->stop_at = 0; mm_rip_stop(r->rip); return 1; }
    return 0;
}
static void set_status(mm_recorder *r, const char *s) { snprintf(r->view.status, sizeof r->view.status, "%.250s", s); }
mm_recorder *mm_recorder_new(mm_theme *t, mm_cdmon *mon, mm_recorder_cb cb)
{
    mm_recorder *r = calloc(1, sizeof *r);
    r->mon = mon; r->cb = cb;
    int rc[4], w = 0;
    if (mm_settings_load_rect("MMJB Recorder", rc) && rc[2] > rc[0]) w = rc[2] - rc[0];
    mm_recwnd_init(&r->view, t, w);
    r->gen = -1; r->cur = -1;
    mm_recorder_sync(r);
    return r;
}
void mm_recorder_free(mm_recorder *r)
{
    if (!r) return;
    if (r->rip) mm_rip_free(r->rip);
    char v[16]; snprintf(v, sizeof v, "%d", r->view.w);
    mm_settings_set_str("MainApp", "RecorderDimX", v);
    free(r);
}
mm_recwnd *mm_recorder_view(mm_recorder *r) { return &r->view; }
void mm_recorder_set_theme(mm_recorder *r, mm_theme *t) { mm_recwnd_set_theme(&r->view, t); }
int mm_recorder_active(const mm_recorder *r) { return r->rip != NULL; }
int mm_recorder_fd(const mm_recorder *r) { return r->rip ? mm_rip_fd(r->rip) : -1; }
static void wave_line(mm_recorder *r)
{
    mm_rip_cfg c;
    mm_rec_config(&c, mm_cdmon_device(r->mon));
    mm_rec_quality_text(&c, r->qual, sizeof r->qual);
    snprintf(r->view.wave, sizeof r->view.wave, "%s", r->qual);
}
static void line_prompt(mm_recorder *r)
{
    set_status(r, r->line == MM_SRC_MIC ? "Press [rec] to begin mic-in recording..." :
                  r->line == MM_SRC_MIXER ? "Press [rec] to begin mixer-in recording..." : "Press [rec] to begin line-in recording...");
}
static void line_row(mm_recorder *r, int i, const char *title)
{
    mm_cd_track *t = &r->disc.t[i];
    memset(t, 0, sizeof *t);
    t->num = i + 1; t->audio = 1;
    snprintf(t->title, sizeof t->title, "%s", title);
    r->view.sel[i] = 1; r->view.tstate[i] = MM_RT_IDLE; r->view.tpct[i] = 0;
    if (r->disc.ntracks < i + 1) r->disc.ntracks = i + 1;
}
int mm_recorder_sync(mm_recorder *r)
{
    mm_recwnd *v = &r->view;
    if (r->rip) return 0;
    int src = mm_rec_source();
    if (src != MM_SRC_CD) {
        if (r->line != src) {
            r->line = src;
            memset(&r->disc, 0, sizeof r->disc);
            line_row(r, 0, LINE_PLACEHOLDER);
            v->first = 0; v->edit_row = -1;
        }
        v->disc = &r->disc;
        v->artist[0] = v->album[0] = 0;
        line_prompt(r);
        wave_line(r);
        v->wave_pct = -1;
        return 1;
    }
    if (r->line) { r->line = 0; r->gen = -1; }
    const mm_cd_disc *d = mm_cdmon_disc(r->mon);
    int g = mm_cdmon_generation(r->mon);
    if (g != r->gen) {
        r->gen = g;
        if (d) {
            r->disc = *d;
            for (int i = 0; i < MM_CD_MAX_TRACKS; i++) { v->sel[i] = i < d->ntracks && d->t[i].audio; v->tstate[i] = MM_RT_IDLE; v->tpct[i] = 0; }
        }
        v->first = 0; v->edit_row = -1;
    } else if (d) {
        for (int i = 0; i < d->ntracks; i++) r->disc.t[i] = d->t[i];
        snprintf(r->disc.artist, sizeof r->disc.artist, "%s", d->artist);
        snprintf(r->disc.album, sizeof r->disc.album, "%s", d->album);
        r->disc.year = d->year;
        snprintf(r->disc.genre, sizeof r->disc.genre, "%s", d->genre);
    }
    v->disc = d ? &r->disc : NULL;
    snprintf(v->artist, sizeof v->artist, "%s", d ? r->disc.artist : "");
    snprintf(v->album, sizeof v->album, "%s", d ? r->disc.album : "");
    set_status(r, mm_cdmon_status(r->mon));
    wave_line(r);
    v->wave_pct = -1;
    return 1;
}
static int start(mm_recorder *r)
{
    mm_recwnd *v = &r->view;
    if (r->rip || r->start_at > 0) return 0;
    if (!v->disc && !r->line) {
        if (r->cb.message) r->cb.message(r->cb.user, "Message", "You must first put an audio CD into the drive before starting a recording.");
        return 0;
    }
    if (v->edit_row >= 0) mm_recorder_action(r, MM_RA_RENAME, v->edit_row);
    r->start_at = r->stop_at = 0;
    if (mm_opt_int(169, 1323)) {
        double t = mono_now(), d = 0;
        if (mm_opt_int(169, 1316)) d = mm_opt_int(169, 1308);
        else if (mm_opt_int(169, 1317)) d = parse_when(mm_opt_get(169, 1309) ? mm_opt_get(169, 1309) : "");
        if (d < 0) { if (r->cb.message) r->cb.message(r->cb.user, "Delayed Recording", "The start time is not valid ([mm/dd/yyyy] [hh:mm]:ss)."); return 0; }
        double stop = -1;
        if (mm_opt_int(169, 1311)) stop = d + mm_opt_int(169, 1313);
        else if (mm_opt_int(169, 1310)) stop = parse_when(mm_opt_get(169, 1312) ? mm_opt_get(169, 1312) : "");
        if (stop > 0) r->stop_at = t + stop;
        if (d > 0) {
            r->start_at = t + d;
            set_status(r, "Waiting to record...");
            v->recording = 1;
            return 1;
        }
    }
    return begin(r);
}
static int begin(mm_recorder *r)
{
    mm_recwnd *v = &r->view;
    if (!v->disc && !r->line) { v->recording = 0; set_status(r, "No Audio CD in drive."); return 1; }
    mm_rec_config(&r->cfg, mm_cdmon_device(r->mon));
    char err[256] = "";
    if (r->line) {
        int i = r->disc.ntracks - 1;
        if (!strcmp(r->disc.t[i].title, LINE_PLACEHOLDER)) mm_rip_capture_name(r->line, r->disc.t[i].num, r->disc.t[i].title, sizeof r->disc.t[i].title);
        mm_cd_disc one = r->disc;
        one.ntracks = 1; one.t[0] = r->disc.t[i];
        r->cfg.source = r->line;
        r->rip = mm_rip_start_capture(&r->cfg, &one, err, sizeof err);
        if (r->rip) { r->line_base = i; v->tstate[i] = MM_RT_QUEUED; v->recording = 1; r->done = r->failed = 0; r->cur = -1; r->all_sel = 1;
                      mm_rec_quality_text(&r->cfg, r->qual, sizeof r->qual); set_status(r, "Recording started..."); if (r->cb.session) r->cb.session(r->cb.user, 1); return 1; }
        v->recording = 0;
        if (r->cb.message) r->cb.message(r->cb.user, "Message", err);
        return 0;
    }
    r->rip = mm_rip_start(&r->cfg, &r->disc, v->sel, err, sizeof err);
    if (!r->rip) {
        v->recording = 0;
        if (r->cb.message) r->cb.message(r->cb.user, "Message", err);
        return 0;
    }
    r->all_sel = 1;
    for (int i = 0; i < r->disc.ntracks; i++) {
        if (r->disc.t[i].audio && !v->sel[i]) r->all_sel = 0;
        v->tstate[i] = v->sel[i] && r->disc.t[i].audio ? MM_RT_QUEUED : MM_RT_IDLE;
        v->tpct[i] = 0;
    }
    v->recording = 1;
    r->done = r->failed = 0; r->cur = -1;
    mm_rec_quality_text(&r->cfg, r->qual, sizeof r->qual);
    set_status(r, "Recording started...");
    if (r->cb.session) r->cb.session(r->cb.user, 1);
    return 1;
}
int mm_recorder_action(mm_recorder *r, int act, int arg)
{
    mm_recwnd *v = &r->view;
    switch (act) {
    case MM_RA_START: return start(r);
    case MM_RA_STOP:
        if (!r->rip && r->start_at > 0) { r->start_at = r->stop_at = 0; v->recording = 0; set_status(r, "Ready."); return 1; }
        if (r->rip) { mm_rip_stop(r->rip); set_status(r, r->line ? "Stopping..." : "Stopping after this track..."); }
        return 1;
    case MM_RA_CANCEL:
        if (r->rip) mm_rip_cancel(r->rip);
        else if (r->start_at > 0) { r->start_at = r->stop_at = 0; v->recording = 0; set_status(r, "Ready."); }
        return 1;
    case MM_RA_EJECT:
        if (r->rip) return 0;
        if (mm_cd_eject(mm_cdmon_device(r->mon)) && r->cb.message)
            r->cb.message(r->cb.user, "Recorder", "The drive could not be opened (is the disc in use?).");
        mm_cdmon_poll(r->mon);
        return mm_recorder_sync(r);
    case MM_RA_ALL: case MM_RA_NONE_SEL:
        if (r->rip || !v->disc) return 0;
        for (int i = 0; i < r->disc.ntracks; i++) v->sel[i] = act == MM_RA_ALL && r->disc.t[i].audio;
        return 1;
    case MM_RA_REFRESH:
        if (r->rip) return 0;
        mm_cdmon_rescan(r->mon, 1);
        r->gen = -1;
        return mm_recorder_sync(r);
    case MM_RA_TOGGLE:
        if (r->rip || !v->disc || arg < 0 || arg >= r->disc.ntracks || !r->disc.t[arg].audio) return 0;
        v->sel[arg] = !v->sel[arg];
        return 1;
    case MM_RA_RENAME:
        if (v->edit_row >= 0 && v->edit_row < r->disc.ntracks && v->edit_text[0]) {
            snprintf(r->disc.t[v->edit_row].title, sizeof r->disc.t[0].title, "%s", v->edit_text);
            if (!r->line) mm_cdmon_rename(r->mon, v->edit_row, v->edit_text);
        }
        v->edit_row = -1;
        return 1;
    }
    return 0;
}
int mm_recorder_command(mm_recorder *r, int cmd)
{
    static const struct { int cmd, radio; } q[] = {
        { 32825, 1122 }, { 32827, 1123 }, { 32826, 1246 }, { 32828, 1124 }, { 32830, 1125 }, { 32829, 1247 },
        { 32832, 1127 }, { 32831, 1248 }, { 32833, 1129 }, { 32834, 1130 }, { 32835, 1131 } };
    switch (cmd) {
    case 32817: return mm_recorder_action(r, MM_RA_START, 0);
    case 32819: return mm_recorder_action(r, MM_RA_STOP, 0);
    case 32820: return mm_recorder_action(r, MM_RA_CANCEL, 0);
    case 32821: return mm_recorder_action(r, MM_RA_REFRESH, 0);
    case 32822: return mm_recorder_action(r, MM_RA_ALL, 0);
    case 32823: return mm_recorder_action(r, MM_RA_NONE_SEL, 0);
    }
    static const int fmt[] = { 9141, 9144, 9146 };
    int f = cmd - 34110;
    for (size_t i = 0; i < sizeof q / sizeof q[0]; i++) {
        if (q[i].cmd != cmd && (f < 0 || f > 2)) continue;
        for (size_t k = 0; k < sizeof q / sizeof q[0]; k++) {
            char key[32]; snprintf(key, sizeof key, "148.%d", q[k].radio);
            mm_settings_set_str("Settings", key, k == i && f < 0 ? "1" : "0");
        }
        for (int k = 0; k < 3; k++) { char key[32]; snprintf(key, sizeof key, "148.%d", fmt[k]); mm_settings_set_str("Settings", key, k == f ? "1" : "0"); }
        mm_settings_save();
        mm_recorder_settings_changed(r);
        return 1;
    }
    return 0;
}
static void hattr(FILE *f, const char *name, const char *v)
{
    fprintf(f, "<input type=\"hidden\" name=\"%s\" value=\"", name);
    for (; v && *v; v++) {
        if (*v == '&') fputs("&amp;", f);
        else if (*v == '"') fputs("&quot;", f);
        else if (*v == '<') fputs("&lt;", f);
        else if (*v == '>') fputs("&gt;", f);
        else fputc(*v, f);
    }
    fputs("\">\n", f);
}
int mm_recorder_mb_seed(mm_recorder *r, const char *path)
{
    const mm_cd_disc *d = &r->disc;
    if (d->ntracks < 1) return 0;
    FILE *f = fopen(path, "w");
    if (!f) return 0;
    fputs("<!DOCTYPE html><html><head><meta charset=\"utf-8\"><title>MusicBrainz</title></head>"
          "<body onload=\"document.forms[0].submit()\"><form method=\"post\" action=\"https://musicbrainz.org/release/add\" accept-charset=\"utf-8\">\n", f);
    char k[96], v[64];
    hattr(f, "name", d->album);
    hattr(f, "artist_credit.names.0.name", d->artist);
    if (!r->line) hattr(f, "mediums.0.format", "CD");
    int n = 0;
    for (int i = 0; i < d->ntracks; i++) {
        if (!r->line && !d->t[i].audio) continue;
        snprintf(k, sizeof k, "mediums.0.track.%d.name", n); hattr(f, k, d->t[i].title);
        snprintf(k, sizeof k, "mediums.0.track.%d.number", n); snprintf(v, sizeof v, "%d", n + 1); hattr(f, k, v);
        if (!r->line) { snprintf(k, sizeof k, "mediums.0.track.%d.length", n); snprintf(v, sizeof v, "%d", (int)(d->t[i].sectors * 1000LL / 75)); hattr(f, k, v); }
        if (d->t[i].artist[0] && strcmp(d->t[i].artist, d->artist)) {
            snprintf(k, sizeof k, "mediums.0.track.%d.artist_credit.names.0.name", n); hattr(f, k, d->t[i].artist);
        }
        n++;
    }
    hattr(f, "edit_note", "Seeded by MusicFire Matchbox.");
    char id[32], toc[1400], url[1600];
    if (!r->line && !mm_mb_discid(d, id, toc, sizeof toc)) {
        snprintf(url, sizeof url, "https://musicbrainz.org/cdtoc/attach?id=%s&tracks=%d&toc=%s", id, n, toc);
        hattr(f, "redirect_uri", url);
    }
    fputs("<noscript><input type=\"submit\" value=\"Continue to MusicBrainz\"></noscript></form></body></html>\n", f);
    return fclose(f) ? 0 : n;
}
int mm_recorder_settings_changed(mm_recorder *r)
{
    if (!r->rip) { wave_line(r); return 1; }
    mm_rip_cfg c;
    mm_rec_config(&c, mm_cdmon_device(r->mon));
    char now[64];
    mm_rec_enc_text(&c.enc, now, sizeof now);
    if (!strcmp(now, r->qual) && !memcmp(&c.enc, &r->cfg.enc, sizeof c.enc)) return 0;
    r->cfg.enc = c.enc;
    mm_rip_set_encoder(r->rip, &c.enc);
    char t[160];
    snprintf(t, sizeof t, "Next tracks: %s", now);
    set_status(r, t);
    return 1;
}
int mm_recorder_events(mm_recorder *r)
{
    if (!r->rip) return 0;
    mm_recwnd *v = &r->view;
    mm_rip_event e;
    int redraw = 0, over = 0;
    char t[300];
    while (mm_rip_poll(r->rip, &e)) {
        redraw = 1;
        if (r->line && e.track >= 0) {
            e.track += r->line_base;
            if (e.track >= MM_CD_MAX_TRACKS) continue;
        }
        switch (e.kind) {
        case MM_RIP_EV_TRACK_NEW:
            line_row(r, e.track, e.msg);
            v->tstate[e.track] = MM_RT_QUEUED;
            set_status(r, "Recording started...");
            break;
        case MM_RIP_EV_TRACK_START:
            r->cur = e.track;
            mm_rec_enc_text(&e.enc, r->qual, sizeof r->qual);
            snprintf(v->wave, sizeof v->wave, "%s", r->qual);
            v->tstate[e.track] = MM_RT_RECORDING; v->tpct[e.track] = 0; v->wave_pct = 0;
            v->nwave = 0; v->wave_prev = 0;
            snprintf(t, sizeof t, "Recording track %d", r->disc.t[e.track].num);
            set_status(r, t);
            { int vis = v->grid.h / 16; if (vis > 0 && (e.track < v->first || e.track >= v->first + vis)) v->first = e.track; }
            break;
        case MM_RIP_EV_PROGRESS:
            if (r->line) {
                r->disc.t[e.track].sectors = (int)(e.frames / 588);
                snprintf(v->wave, sizeof v->wave, "%s", r->qual);
                break;
            }
            v->tpct[e.track] = e.pct; v->wave_pct = e.pct;
            if (e.pct > v->wave_prev && v->nwave < (int)(sizeof v->wave_sl / sizeof *v->wave_sl)) {
                v->wave_sl[v->nwave].p0 = (short)v->wave_prev; v->wave_sl[v->nwave].p1 = (short)e.pct;
                v->wave_sl[v->nwave].peak = e.peak_l + e.peak_r;
                v->nwave++;
            }
            if (e.pct > v->wave_prev) v->wave_prev = e.pct;
            snprintf(v->wave, sizeof v->wave, "%s %d.%dx", r->qual, e.speed_x10 / 10, e.speed_x10 % 10);
            break;
        case MM_RIP_EV_ANALOG_RETRY:
            set_status(r, e.msg);
            break;
        case MM_RIP_EV_TRACK_DONE:
            v->tstate[e.track] = MM_RT_DONE; v->tpct[e.track] = 100; v->sel[e.track] = 0;
            r->done++;
            if (r->cb.track_done) r->cb.track_done(r->cb.user, e.path, &r->disc, e.track);
            break;
        case MM_RIP_EV_TRACK_FAIL:
            if (e.track >= 0) v->tstate[e.track] = MM_RT_FAILED;
            r->failed++;
            snprintf(t, sizeof t, "Track %d: %s", e.track >= 0 && e.track < r->disc.ntracks ? r->disc.t[e.track].num : 0, e.msg);
            set_status(r, t);
            break;
        case MM_RIP_EV_FINISHED: case MM_RIP_EV_CANCELLED:
            over = 1;
            for (int i = 0; i < r->disc.ntracks; i++)
                if (v->tstate[i] == MM_RT_QUEUED || v->tstate[i] == MM_RT_RECORDING) v->tstate[i] = MM_RT_IDLE;
            if (e.msg[0]) set_status(r, e.msg);
            else if (e.kind == MM_RIP_EV_CANCELLED) set_status(r, "Recording cancelled.");
            else if (!r->failed) set_status(r, "Ready.");
            break;
        }
    }
    if (over) {
        mm_rip_free(r->rip);
        r->rip = NULL;
        v->recording = 0; v->wave_pct = -1;
        snprintf(v->wave, sizeof v->wave, "%s", r->qual);
        if (r->cb.session) r->cb.session(r->cb.user, 0);
        if (!r->line && mm_opt_int(125, 1293) && !r->failed && (!mm_opt_int(125, 1295) || r->all_sel)) mm_rec_done_sound();
        if (!r->line && mm_opt_int(125, 1294) && !r->failed && (!mm_opt_int(125, 1295) || r->all_sel)) { mm_cd_eject(mm_cdmon_device(r->mon)); mm_cdmon_poll(r->mon); }
        r->gen = -2;
        r->gen = mm_cdmon_generation(r->mon);
        if (r->line) {
            int last = r->disc.ntracks - 1;
            if (v->tstate[last] == MM_RT_DONE && last + 1 < MM_CD_MAX_TRACKS) line_row(r, last + 1, LINE_PLACEHOLDER);
            else if (v->tstate[last] != MM_RT_DONE) { snprintf(r->disc.t[last].title, sizeof r->disc.t[last].title, "%s", LINE_PLACEHOLDER); v->tstate[last] = MM_RT_IDLE; }
            if (!r->failed && e.kind != MM_RIP_EV_CANCELLED) line_prompt(r);
        }
    }
    return redraw;
}
