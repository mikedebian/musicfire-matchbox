#ifndef MMJB_TAGS_H
#define MMJB_TAGS_H
#include <stddef.h>
enum {
    MM_F_TITLE = 0x1b4, MM_F_ALBUM = 0x1fc, MM_F_ARTIST = 0x1cc, MM_F_TRACKNO = 0x238, MM_F_MODE = 0x154,
    MM_F_GENRE = 0x22c, MM_F_MOOD = 0x34, MM_F_PREF = 0x6c, MM_F_SITUATION = 0x50, MM_F_TEMPO = 0x18,
    MM_F_FILENAME = 0x5bc, MM_F_TIME = 0x58c, MM_F_YEAR = 0x208, MM_F_COMMERCIAL = 0x2b4,
    MM_F_ARTISTURL = 0x29c, MM_F_FILEURL = 0x290, MM_F_BITRATE = 0x5a4
};
#define MM_NFIELDS 17
extern const int mm_field_ids[MM_NFIELDS];
const char *mm_field_name(int id);
typedef struct {
    char title[256], artist[256], album[256], genre[64], mood[64], pref[64], situation[64], tempo[64];
    char commercial[256], artist_url[256], file_url[256], mode[32];
    int track, year;
    char album_artist[256];
} mm_tag;
typedef struct {
    mm_tag v1, v2;
    int has_v1, has_v2, has_old;
    mm_tag t;
    int ms, kbps;
} mm_fileinfo;
void mm_tags_init(const char *data_dir);
int mm_tags_read(const char *path, mm_fileinfo *fi);
int mm_tags_mismatch(const mm_fileinfo *fi);
int mm_tags_write_mp3(const char *path, const mm_tag *t, int v1, int v2, char *err, size_t errn);
int mm_tags_remove_mp3(const char *path, int v1, int v2);
typedef struct {
    char *lyrics, *notes, *bio;
    unsigned char *art; size_t artn; char art_mime[32];
    int art_front;
} mm_tagx;
enum { MM_TX_LYRICS = 1, MM_TX_NOTES = 2, MM_TX_BIO = 4, MM_TX_ART = 8 };
int mm_tags_read_x(const char *path, mm_tagx *x);
void mm_tagx_free(mm_tagx *x);
enum {
    MM_TF_TITLE = 1 << 0, MM_TF_ARTIST = 1 << 1, MM_TF_ALBUM = 1 << 2, MM_TF_AARTIST = 1 << 3, MM_TF_GENRE = 1 << 4,
    MM_TF_YEAR = 1 << 5, MM_TF_TRACK = 1 << 6, MM_TF_MOOD = 1 << 7, MM_TF_PREF = 1 << 8, MM_TF_SITUATION = 1 << 9,
    MM_TF_TEMPO = 1 << 10, MM_TF_COMMERCIAL = 1 << 11, MM_TF_ARTISTURL = 1 << 12, MM_TF_FILEURL = 1 << 13,
    MM_TF_ALL = (1 << 14) - 1
};
typedef enum { MM_FMT_UNKNOWN = 0, MM_FMT_MP3, MM_FMT_FLAC, MM_FMT_OGG_VORBIS, MM_FMT_OPUS, MM_FMT_ASF, MM_FMT_WAV } mm_tagfmt;
mm_tagfmt mm_tag_format(const char *path);
const char *mm_tagfmt_name(mm_tagfmt f);
unsigned mm_tag_fields_supported(mm_tagfmt f);
int mm_tag_extras_supported(mm_tagfmt f);
unsigned mm_tag_changes(const mm_tag *a, const mm_tag *b);
int mm_tags_update(const char *path, const mm_tag *t, unsigned changed, const mm_tagx *x, int xwhich,
                   int id3v1, int id3v2, char *err, size_t errn);
int mm_tags_write_mp3_fields(const char *path, const mm_tag *t, unsigned fields, const mm_tagx *x, int xwhich,
                             int v1, int v2, char *err, size_t errn);
unsigned char *mm_id3v2_update(const unsigned char *old, size_t oldn, const mm_tag *t, unsigned fields,
                               const mm_tagx *x, int xwhich, size_t *len);
const char *mm_genre_name(int n);
int mm_genre_index(const char *name);
const char *mm_param_item(const char *list, int i);
void mm_tag_field(const mm_tag *t, int field, char *out, size_t n);
#endif
