/*
 * local_storage.c — Thread-safe persistent KV storage for both
 * Cocos2dxLocalStorage (ux0:data/nevergone/save/localstorage.kv) and
 * Cocos2dxHelper / CCUserDefault (ux0:data/nevergone/save/prefs.kv).
 *
 * On-disk format: one UTF-8 line per entry: "<escaped_key>\t<escaped_val>\n"
 * Escape sequences: \\ -> \\\\, \n -> \\n, \r -> \\r, \t -> \\t.
 * Atomic persistence: write .tmp -> fflush + ferror check + fclose -> remove old -> rename.
 */
#include "reimpl/local_storage.h"
#include "reimpl/logger.h"

#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>

#ifndef DATA_PATH
#define DATA_PATH "ux0:data/nevergone/"
#endif

#define KV_MAX_ENTRIES NG_KV_MAX_ENTRIES
#define KV_KEY_MAX     NG_KV_KEY_MAX
#define KV_VAL_MAX     NG_KV_VAL_MAX
#define KV_LINE_MAX    (2 * (KV_KEY_MAX + KV_VAL_MAX) + 16)

typedef struct {
    int  used;
    char key[KV_KEY_MAX];
    char val[KV_VAL_MAX];
} KvEntry;

typedef struct {
    pthread_mutex_t mtx;
    int             loaded;
    int             dirty;
    int             save_count;
    int             get_log_count;
    const char     *tag;
    char            file_path[256];
    KvEntry        *entries; /* lazily allocated (KV_MAX_ENTRIES) to keep static .bss lean */
} KvStore;

static KvStore g_ls_store = {
    .mtx = PTHREAD_MUTEX_INITIALIZER,
    .tag = "localstorage",
};

static KvStore g_prefs_store = {
    .mtx = PTHREAD_MUTEX_INITIALIZER,
    .tag = "prefs",
};

static int kv_write_escaped(FILE *f, const char *s) {
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
        int rc;
        switch (*p) {
            case '\\': rc = fputs("\\\\", f); break;
            case '\n': rc = fputs("\\n", f);  break;
            case '\r': rc = fputs("\\r", f);  break;
            case '\t': rc = fputs("\\t", f);  break;
            default:   rc = fputc((int)*p, f); break;
        }
        if (rc == EOF) return -1;
    }
    return 0;
}

static size_t kv_unescape(const char *src, char *dst, size_t dst_sz) {
    if (!dst || dst_sz == 0) return 0;
    size_t out = 0;
    for (const char *p = src; *p && out + 1 < dst_sz; p++) {
        if (*p == '\\' && p[1] != '\0') {
            p++;
            switch (*p) {
                case 'n':  dst[out++] = '\n'; break;
                case 'r':  dst[out++] = '\r'; break;
                case 't':  dst[out++] = '\t'; break;
                case '\\': dst[out++] = '\\'; break;
                default:
                    /* Preserve unknown escape verbatim for backwards compatibility */
                    dst[out++] = '\\';
                    if (out + 1 < dst_sz) dst[out++] = *p;
                    break;
            }
        } else {
            dst[out++] = *p;
        }
    }
    dst[out] = '\0';
    return out;
}

static int kv_count_used_locked(const KvStore *st) {
    if (!st->entries) return 0;
    int n = 0;
    for (int i = 0; i < KV_MAX_ENTRIES; i++) {
        if (st->entries[i].used) n++;
    }
    return n;
}

static void kv_ensure_save_dirs(void) {
    sceIoMkdir("ux0:data", 0777);
    sceIoMkdir("ux0:data/nevergone", 0777);
    sceIoMkdir(DATA_PATH "save", 0777);
}

static int kv_save_locked(KvStore *st) {
    if (!st->file_path[0] || !st->entries) return 0;
    kv_ensure_save_dirs();

    char tmp_path[280];
    snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", st->file_path);

    FILE *f = fopen(tmp_path, "wb");
    if (!f) {
        LOGW("[KV] %s: failed to open %s for atomic save (errno=%d)",
             st->tag, tmp_path, errno);
        return 0;
    }

    int written_entries = 0;
    int io_err = 0;
    for (int i = 0; i < KV_MAX_ENTRIES; i++) {
        if (!st->entries[i].used) continue;
        if (kv_write_escaped(f, st->entries[i].key) < 0 ||
            fputc('\t', f) == EOF ||
            kv_write_escaped(f, st->entries[i].val) < 0 ||
            fputc('\n', f) == EOF) {
            io_err = 1;
            break;
        }
        written_entries++;
    }

    if (!io_err && fflush(f) != 0) io_err = 1;
    if (!io_err && ferror(f)) io_err = 1;
    long tmp_bytes = (!io_err) ? ftell(f) : -1;
    if (fclose(f) != 0) io_err = 1;

    if (io_err) {
        LOGW("[KV] %s: write/flush failed for %s (keeping existing %s)",
             st->tag, tmp_path, st->file_path);
        sceIoRemove(tmp_path);
        return 0;
    }

    /* Atomic replace on PS Vita / Vita3K (FAT32/hostFS requires removing destination first) */
    sceIoRemove(st->file_path);
    int ren_rc = sceIoRename(tmp_path, st->file_path);
    if (ren_rc < 0) {
        LOGW("[KV] %s: sceIoRename(%s -> %s) failed (0x%08x); falling back to direct write",
             st->tag, tmp_path, st->file_path, (unsigned)ren_rc);
        FILE *src = fopen(tmp_path, "rb");
        FILE *dst = src ? fopen(st->file_path, "wb") : NULL;
        int fb_ok = 0;
        if (src && dst) {
            char buf[2048];
            size_t n;
            fb_ok = 1;
            while ((n = fread(buf, 1, sizeof(buf), src)) > 0) {
                if (fwrite(buf, 1, n, dst) != n) {
                    fb_ok = 0;
                    break;
                }
            }
            if (fb_ok && (fflush(dst) != 0 || ferror(dst))) fb_ok = 0;
        }
        if (src) fclose(src);
        if (dst && fclose(dst) != 0) fb_ok = 0;
        sceIoRemove(tmp_path);
        if (!fb_ok) {
            LOGE("[KV] %s: fallback save failed for %s", st->tag, st->file_path);
            return 0;
        }
    }

    st->dirty = 0;
    st->save_count++;
    if (st->save_count <= 8 || (st->save_count % 32) == 0) {
        LOGI("[KV] %s: saved %d entries (%ld B) -> %s (save #%d)",
             st->tag, written_entries, tmp_bytes, st->file_path, st->save_count);
    }
    return 1;
}

static void kv_load_locked(KvStore *st, const char *path) {
    if (st->loaded) return;
    snprintf(st->file_path, sizeof(st->file_path), "%s", path);
    if (!st->entries) {
        st->entries = (KvEntry *)calloc(KV_MAX_ENTRIES, sizeof(KvEntry));
        if (!st->entries) {
            LOGE("[KV] %s: OOM allocating %u entries", st->tag, (unsigned)KV_MAX_ENTRIES);
            return;
        }
    } else {
        memset(st->entries, 0, sizeof(KvEntry) * KV_MAX_ENTRIES);
    }
    st->loaded = 1;
    st->dirty = 0;

    FILE *f = fopen(path, "rb");
    if (!f) {
        LOGI("[KV] %s: no existing file at %s (starting fresh)", st->tag, path);
        return;
    }

    char *line = (char *)malloc(KV_LINE_MAX);
    if (!line) {
        fclose(f);
        LOGE("[KV] %s: OOM allocating line buffer (%u B)", st->tag, (unsigned)KV_LINE_MAX);
        return;
    }

    int idx = 0;
    int skipped = 0;
    while (fgets(line, KV_LINE_MAX, f) && idx < KV_MAX_ENTRIES) {
        size_t len = strlen(line);
        /* Drain remainder of any over-long line so it never splits into a bogus record */
        if (len > 0 && line[len - 1] != '\n') {
            int ch;
            while ((ch = fgetc(f)) != EOF && ch != '\n') {}
        }
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) {
            line[--len] = '\0';
        }
        if (len == 0) continue;

        char *tab = strchr(line, '\t');
        if (!tab) {
            skipped++;
            continue;
        }
        *tab = '\0';

        char key_unesc[KV_KEY_MAX];
        kv_unescape(line, key_unesc, sizeof(key_unesc));
        if (!key_unesc[0]) {
            skipped++;
            continue;
        }

        /* Deduplicate if the same key appeared more than once on disk (last wins) */
        int slot = -1;
        for (int i = 0; i < idx; i++) {
            if (st->entries[i].used && strcmp(st->entries[i].key, key_unesc) == 0) {
                slot = i;
                break;
            }
        }
        if (slot < 0) slot = idx++;

        st->entries[slot].used = 1;
        snprintf(st->entries[slot].key, KV_KEY_MAX, "%s", key_unesc);
        kv_unescape(tab + 1, st->entries[slot].val, KV_VAL_MAX);
    }
    free(line);
    fclose(f);
    LOGI("[KV] %s: loaded %d entries from %s (skipped=%d)", st->tag, idx, path, skipped);
}

static int kv_get(KvStore *st, const char *path,
                  const char *key, char *out, size_t out_sz) {
    if (!key || !key[0]) return 0;
    pthread_mutex_lock(&st->mtx);
    if (!st->loaded) kv_load_locked(st, path);
    if (st->entries) {
        for (int i = 0; i < KV_MAX_ENTRIES; i++) {
            if (st->entries[i].used && strcmp(st->entries[i].key, key) == 0) {
                size_t vlen = strlen(st->entries[i].val);
                if (out && out_sz > 0) {
                    if (vlen >= out_sz) {
                        LOGW("[KV] %s: get(\"%s\") caller buffer %u B < value %u B (truncating)",
                             st->tag, key, (unsigned)out_sz, (unsigned)vlen);
                    }
                    snprintf(out, out_sz, "%s", st->entries[i].val);
                }
                pthread_mutex_unlock(&st->mtx);
                return 1;
            }
        }
    }
    pthread_mutex_unlock(&st->mtx);
    return 0;
}

static int kv_set(KvStore *st, const char *path,
                  const char *key, const char *val) {
    if (!key || !key[0]) return 0;
    const char *safe_val = val ? val : "";
    size_t klen = strlen(key);
    size_t vlen = strlen(safe_val);
    if (klen >= KV_KEY_MAX) {
        LOGW("[KV] %s: key length %u >= %u (truncating)",
             st->tag, (unsigned)klen, (unsigned)KV_KEY_MAX);
    }
    if (vlen >= KV_VAL_MAX) {
        LOGW("[KV] %s: value for \"%.*s\" length %u >= %u (truncating)",
             st->tag, 64, key, (unsigned)vlen, (unsigned)KV_VAL_MAX);
    }

    pthread_mutex_lock(&st->mtx);
    if (!st->loaded) kv_load_locked(st, path);
    if (!st->entries) {
        pthread_mutex_unlock(&st->mtx);
        return 0;
    }

    int slot = -1;
    for (int i = 0; i < KV_MAX_ENTRIES; i++) {
        if (st->entries[i].used && strcmp(st->entries[i].key, key) == 0) {
            slot = i;
            break;
        }
        if (slot < 0 && !st->entries[i].used) slot = i;
    }

    if (slot < 0) {
        LOGW("[KV] %s: store full (%d entries), dropping key=\"%.*s\"",
             st->tag, KV_MAX_ENTRIES, 64, key);
        pthread_mutex_unlock(&st->mtx);
        return 0;
    }

    /* Skip redundant disk writes when value is unchanged */
    int changed = (!st->entries[slot].used ||
                   strncmp(st->entries[slot].val, safe_val, KV_VAL_MAX - 1) != 0 ||
                   strlen(st->entries[slot].val) != (vlen < KV_VAL_MAX ? vlen : (size_t)(KV_VAL_MAX - 1)));
    st->entries[slot].used = 1;
    snprintf(st->entries[slot].key, KV_KEY_MAX, "%s", key);
    snprintf(st->entries[slot].val, KV_VAL_MAX, "%s", safe_val);
    if (changed) {
        st->dirty = 1;
        kv_save_locked(st);
    }
    pthread_mutex_unlock(&st->mtx);
    return 1;
}

static int kv_remove(KvStore *st, const char *path, const char *key) {
    if (!key || !key[0]) return 0;
    pthread_mutex_lock(&st->mtx);
    if (!st->loaded) kv_load_locked(st, path);
    int removed = 0;
    if (st->entries) {
        for (int i = 0; i < KV_MAX_ENTRIES; i++) {
            if (st->entries[i].used && strcmp(st->entries[i].key, key) == 0) {
                st->entries[i].used = 0;
                st->entries[i].key[0] = '\0';
                st->entries[i].val[0] = '\0';
                st->dirty = 1;
                kv_save_locked(st);
                removed = 1;
                break;
            }
        }
    }
    pthread_mutex_unlock(&st->mtx);
    return removed;
}

/* --------------------------------------------------------------------------
 * Cocos2dxLocalStorage API
 * -------------------------------------------------------------------------- */
int local_storage_init(const char *db_name, const char *table_name) {
    pthread_mutex_lock(&g_ls_store.mtx);
    kv_load_locked(&g_ls_store, DATA_PATH "save/localstorage.kv");
    int count = kv_count_used_locked(&g_ls_store);
    int ok = (g_ls_store.entries != NULL) ? 1 : 0;
    pthread_mutex_unlock(&g_ls_store.mtx);
    LOGI("[KV] local_storage_init(db=\"%s\", table=\"%s\") -> ok=%d entries=%d",
         db_name ? db_name : "", table_name ? table_name : "", ok, count);
    return ok;
}

void local_storage_destroy(void) {
    pthread_mutex_lock(&g_ls_store.mtx);
    int count = kv_count_used_locked(&g_ls_store);
    int saved = 0;
    if (g_ls_store.loaded && g_ls_store.entries) {
        saved = kv_save_locked(&g_ls_store);
    }
    pthread_mutex_unlock(&g_ls_store.mtx);
    LOGI("[KV] local_storage_destroy() -> entries=%d saved=%d (%s)",
         count, saved, DATA_PATH "save/localstorage.kv");
}

void local_storage_set_item(const char *key, const char *value) {
    const char *v = value ? value : "";
    int ok = kv_set(&g_ls_store, DATA_PATH "save/localstorage.kv", key, v);
    LOGI("[KV] local_storage setItem(\"%s\", len=%u) -> ok=%d",
         key ? key : "(null)", (unsigned)strlen(v), ok);
}

int local_storage_get_item(const char *key, char *out_buf, size_t out_sz) {
    int found = kv_get(&g_ls_store, DATA_PATH "save/localstorage.kv", key, out_buf, out_sz);
    int log_n = __sync_add_and_fetch(&g_ls_store.get_log_count, 1);
    if (log_n <= 32) {
        LOGI("[KV] local_storage getItem(\"%s\") -> found=%d (len=%u)",
             key ? key : "(null)", found,
             (found && out_buf) ? (unsigned)strlen(out_buf) : 0u);
    }
    return found;
}

void local_storage_remove_item(const char *key) {
    int removed = kv_remove(&g_ls_store, DATA_PATH "save/localstorage.kv", key);
    LOGI("[KV] local_storage removeItem(\"%s\") -> removed=%d",
         key ? key : "(null)", removed);
}

/* --------------------------------------------------------------------------
 * CCUserDefault / SharedPreferences API
 * -------------------------------------------------------------------------- */
void ng_prefs_init(void) {
    pthread_mutex_lock(&g_prefs_store.mtx);
    kv_load_locked(&g_prefs_store, DATA_PATH "save/prefs.kv");
    int count = kv_count_used_locked(&g_prefs_store);
    pthread_mutex_unlock(&g_prefs_store.mtx);
    LOGI("[KV] ng_prefs_init() -> entries=%d (%s)", count, DATA_PATH "save/prefs.kv");
}

void ng_prefs_flush(void) {
    pthread_mutex_lock(&g_prefs_store.mtx);
    int count = kv_count_used_locked(&g_prefs_store);
    int saved = 0;
    if (g_prefs_store.loaded && g_prefs_store.entries) {
        saved = kv_save_locked(&g_prefs_store);
    }
    pthread_mutex_unlock(&g_prefs_store.mtx);
    LOGI("[KV] ng_prefs_flush() -> entries=%d saved=%d (%s)",
         count, saved, DATA_PATH "save/prefs.kv");
}

int ng_prefs_get_bool(const char *key, int def_val) {
    char buf[32];
    if (!kv_get(&g_prefs_store, DATA_PATH "save/prefs.kv", key, buf, sizeof(buf))) {
        return def_val ? 1 : 0;
    }
    return (buf[0] == '1' || buf[0] == 't' || buf[0] == 'T') ? 1 : 0;
}

int ng_prefs_get_int(const char *key, int def_val) {
    char buf[64];
    if (!kv_get(&g_prefs_store, DATA_PATH "save/prefs.kv", key, buf, sizeof(buf))) {
        return def_val;
    }
    char *end = NULL;
    long v = strtol(buf, &end, 10);
    return (end && end != buf) ? (int)v : def_val;
}

float ng_prefs_get_float(const char *key, float def_val) {
    char buf[64];
    if (!kv_get(&g_prefs_store, DATA_PATH "save/prefs.kv", key, buf, sizeof(buf))) {
        return def_val;
    }
    char *end = NULL;
    double v = strtod(buf, &end);
    return (end && end != buf) ? (float)v : def_val;
}

double ng_prefs_get_double(const char *key, double def_val) {
    char buf[64];
    if (!kv_get(&g_prefs_store, DATA_PATH "save/prefs.kv", key, buf, sizeof(buf))) {
        return def_val;
    }
    char *end = NULL;
    double v = strtod(buf, &end);
    return (end && end != buf) ? v : def_val;
}

int ng_prefs_get_string(const char *key, const char *def_val, char *out, size_t out_sz) {
    if (kv_get(&g_prefs_store, DATA_PATH "save/prefs.kv", key, out, out_sz)) {
        return 1;
    }
    if (out && out_sz > 0) snprintf(out, out_sz, "%s", def_val ? def_val : "");
    return 0;
}

void ng_prefs_set_bool(const char *key, int val) {
    kv_set(&g_prefs_store, DATA_PATH "save/prefs.kv", key, val ? "1" : "0");
}

void ng_prefs_set_int(const char *key, int val) {
    char buf[32];
    snprintf(buf, sizeof(buf), "%d", val);
    kv_set(&g_prefs_store, DATA_PATH "save/prefs.kv", key, buf);
}

void ng_prefs_set_float(const char *key, float val) {
    char buf[64];
    snprintf(buf, sizeof(buf), "%.6f", (double)val);
    kv_set(&g_prefs_store, DATA_PATH "save/prefs.kv", key, buf);
}

void ng_prefs_set_double(const char *key, double val) {
    char buf[64];
    snprintf(buf, sizeof(buf), "%.12g", val);
    kv_set(&g_prefs_store, DATA_PATH "save/prefs.kv", key, buf);
}

void ng_prefs_set_string(const char *key, const char *val) {
    kv_set(&g_prefs_store, DATA_PATH "save/prefs.kv", key, val ? val : "");
}
