/*
 * local_storage.c — Thread-safe persistent KV storage for both
 * Cocos2dxLocalStorage (ux0:data/nevergone/save/localstorage.kv) and
 * Cocos2dxHelper / CCUserDefault (ux0:data/nevergone/save/prefs.kv).
 */
#include "reimpl/local_storage.h"
#include "reimpl/logger.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/threadmgr.h>

#ifndef DATA_PATH
#define DATA_PATH "ux0:data/nevergone/"
#endif

#define KV_MAX_ENTRIES 512
#define KV_KEY_MAX     128
#define KV_VAL_MAX     512

typedef struct {
    int  used;
    char key[KV_KEY_MAX];
    char val[KV_VAL_MAX];
} KvEntry;

typedef struct {
    SceKernelLwMutexWork mtx;
    int                  mtx_init;
    int                  loaded;
    char                 file_path[256];
    KvEntry              entries[KV_MAX_ENTRIES];
} KvStore;

static KvStore g_ls_store;
static KvStore g_prefs_store;

static void kv_ensure_mtx(KvStore *st, const char *name) {
    if (!st->mtx_init) {
        sceKernelCreateLwMutex(&st->mtx, name, 0, 0, NULL);
        st->mtx_init = 1;
    }
}

static void kv_save_locked(KvStore *st) {
    if (!st->file_path[0]) return;
    sceIoMkdir("ux0:data", 0777);
    sceIoMkdir("ux0:data/nevergone", 0777);
    sceIoMkdir(DATA_PATH "save", 0777);

    char tmp_path[280];
    snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", st->file_path);
    FILE *f = fopen(tmp_path, "wb");
    if (!f) return;

    for (int i = 0; i < KV_MAX_ENTRIES; i++) {
        if (!st->entries[i].used) continue;
        /* Escape newlines/tabs simply as spaces to keep single-line format clean */
        fprintf(f, "%s\t%s\n", st->entries[i].key, st->entries[i].val);
    }
    fclose(f);
    sceIoRemove(st->file_path);
    sceIoRename(tmp_path, st->file_path);
}

static void kv_load_locked(KvStore *st, const char *path) {
    if (st->loaded) return;
    snprintf(st->file_path, sizeof(st->file_path), "%s", path);
    memset(st->entries, 0, sizeof(st->entries));
    st->loaded = 1;

    FILE *f = fopen(path, "rb");
    if (!f) return;

    char line[KV_KEY_MAX + KV_VAL_MAX + 8];
    int idx = 0;
    while (fgets(line, sizeof(line), f) && idx < KV_MAX_ENTRIES) {
        size_t len = strlen(line);
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) line[--len] = '\0';
        char *tab = strchr(line, '\t');
        if (!tab) continue;
        *tab = '\0';
        st->entries[idx].used = 1;
        snprintf(st->entries[idx].key, KV_KEY_MAX, "%s", line);
        snprintf(st->entries[idx].val, KV_VAL_MAX, "%s", tab + 1);
        idx++;
    }
    fclose(f);
    LOGI("[KV] Loaded %d entries from %s", idx, path);
}

static int kv_get(KvStore *st, const char *path, const char *mtx_name,
                  const char *key, char *out, size_t out_sz) {
    if (!key || !key[0]) return 0;
    kv_ensure_mtx(st, mtx_name);
    sceKernelLockLwMutex(&st->mtx, 1, NULL);
    if (!st->loaded) kv_load_locked(st, path);
    for (int i = 0; i < KV_MAX_ENTRIES; i++) {
        if (st->entries[i].used && strcmp(st->entries[i].key, key) == 0) {
            if (out && out_sz > 0) snprintf(out, out_sz, "%s", st->entries[i].val);
            sceKernelUnlockLwMutex(&st->mtx, 1);
            return 1;
        }
    }
    sceKernelUnlockLwMutex(&st->mtx, 1);
    return 0;
}

static void kv_set(KvStore *st, const char *path, const char *mtx_name,
                   const char *key, const char *val) {
    if (!key || !key[0]) return;
    kv_ensure_mtx(st, mtx_name);
    sceKernelLockLwMutex(&st->mtx, 1, NULL);
    if (!st->loaded) kv_load_locked(st, path);

    int slot = -1;
    for (int i = 0; i < KV_MAX_ENTRIES; i++) {
        if (st->entries[i].used && strcmp(st->entries[i].key, key) == 0) {
            slot = i;
            break;
        }
        if (slot < 0 && !st->entries[i].used) slot = i;
    }
    if (slot >= 0) {
        st->entries[slot].used = 1;
        snprintf(st->entries[slot].key, KV_KEY_MAX, "%s", key);
        snprintf(st->entries[slot].val, KV_VAL_MAX, "%s", val ? val : "");
        /* Strip embedded newlines from value */
        for (char *p = st->entries[slot].val; *p; p++) {
            if (*p == '\n' || *p == '\r') *p = ' ';
        }
        kv_save_locked(st);
    }
    sceKernelUnlockLwMutex(&st->mtx, 1);
}

static void kv_remove(KvStore *st, const char *path, const char *mtx_name, const char *key) {
    if (!key || !key[0]) return;
    kv_ensure_mtx(st, mtx_name);
    sceKernelLockLwMutex(&st->mtx, 1, NULL);
    if (!st->loaded) kv_load_locked(st, path);
    for (int i = 0; i < KV_MAX_ENTRIES; i++) {
        if (st->entries[i].used && strcmp(st->entries[i].key, key) == 0) {
            st->entries[i].used = 0;
            kv_save_locked(st);
            break;
        }
    }
    sceKernelUnlockLwMutex(&st->mtx, 1);
}

/* --------------------------------------------------------------------------
 * Cocos2dxLocalStorage API
 * -------------------------------------------------------------------------- */
int local_storage_init(const char *db_name, const char *table_name) {
    (void)db_name; (void)table_name;
    kv_ensure_mtx(&g_ls_store, "ng_ls_mtx");
    sceKernelLockLwMutex(&g_ls_store.mtx, 1, NULL);
    kv_load_locked(&g_ls_store, DATA_PATH "save/localstorage.kv");
    sceKernelUnlockLwMutex(&g_ls_store.mtx, 1);
    return 1;
}

void local_storage_destroy(void) {
    if (!g_ls_store.mtx_init) return;
    sceKernelLockLwMutex(&g_ls_store.mtx, 1, NULL);
    if (g_ls_store.loaded) kv_save_locked(&g_ls_store);
    sceKernelUnlockLwMutex(&g_ls_store.mtx, 1);
}

void local_storage_set_item(const char *key, const char *value) {
    kv_set(&g_ls_store, DATA_PATH "save/localstorage.kv", "ng_ls_mtx", key, value);
}

int local_storage_get_item(const char *key, char *out_buf, size_t out_sz) {
    return kv_get(&g_ls_store, DATA_PATH "save/localstorage.kv", "ng_ls_mtx", key, out_buf, out_sz);
}

void local_storage_remove_item(const char *key) {
    kv_remove(&g_ls_store, DATA_PATH "save/localstorage.kv", "ng_ls_mtx", key);
}

/* --------------------------------------------------------------------------
 * CCUserDefault / SharedPreferences API
 * -------------------------------------------------------------------------- */
void ng_prefs_init(void) {
    kv_ensure_mtx(&g_prefs_store, "ng_prefs_mtx");
    sceKernelLockLwMutex(&g_prefs_store.mtx, 1, NULL);
    kv_load_locked(&g_prefs_store, DATA_PATH "save/prefs.kv");
    sceKernelUnlockLwMutex(&g_prefs_store.mtx, 1);
}

void ng_prefs_flush(void) {
    if (!g_prefs_store.mtx_init) return;
    sceKernelLockLwMutex(&g_prefs_store.mtx, 1, NULL);
    if (g_prefs_store.loaded) kv_save_locked(&g_prefs_store);
    sceKernelUnlockLwMutex(&g_prefs_store.mtx, 1);
}

int ng_prefs_get_bool(const char *key, int def_val) {
    char buf[32];
    if (!kv_get(&g_prefs_store, DATA_PATH "save/prefs.kv", "ng_prefs_mtx", key, buf, sizeof(buf))) {
        return def_val ? 1 : 0;
    }
    return (buf[0] == '1' || buf[0] == 't' || buf[0] == 'T') ? 1 : 0;
}

int ng_prefs_get_int(const char *key, int def_val) {
    char buf[64];
    if (!kv_get(&g_prefs_store, DATA_PATH "save/prefs.kv", "ng_prefs_mtx", key, buf, sizeof(buf))) {
        return def_val;
    }
    return atoi(buf);
}

float ng_prefs_get_float(const char *key, float def_val) {
    char buf[64];
    if (!kv_get(&g_prefs_store, DATA_PATH "save/prefs.kv", "ng_prefs_mtx", key, buf, sizeof(buf))) {
        return def_val;
    }
    return (float)strtod(buf, NULL);
}

double ng_prefs_get_double(const char *key, double def_val) {
    char buf[64];
    if (!kv_get(&g_prefs_store, DATA_PATH "save/prefs.kv", "ng_prefs_mtx", key, buf, sizeof(buf))) {
        return def_val;
    }
    return strtod(buf, NULL);
}

int ng_prefs_get_string(const char *key, const char *def_val, char *out, size_t out_sz) {
    if (kv_get(&g_prefs_store, DATA_PATH "save/prefs.kv", "ng_prefs_mtx", key, out, out_sz)) {
        return 1;
    }
    if (out && out_sz > 0) snprintf(out, out_sz, "%s", def_val ? def_val : "");
    return 0;
}

void ng_prefs_set_bool(const char *key, int val) {
    kv_set(&g_prefs_store, DATA_PATH "save/prefs.kv", "ng_prefs_mtx", key, val ? "1" : "0");
}

void ng_prefs_set_int(const char *key, int val) {
    char buf[32];
    snprintf(buf, sizeof(buf), "%d", val);
    kv_set(&g_prefs_store, DATA_PATH "save/prefs.kv", "ng_prefs_mtx", key, buf);
}

void ng_prefs_set_float(const char *key, float val) {
    char buf[64];
    snprintf(buf, sizeof(buf), "%.6f", (double)val);
    kv_set(&g_prefs_store, DATA_PATH "save/prefs.kv", "ng_prefs_mtx", key, buf);
}

void ng_prefs_set_double(const char *key, double val) {
    char buf[64];
    snprintf(buf, sizeof(buf), "%.12g", val);
    kv_set(&g_prefs_store, DATA_PATH "save/prefs.kv", "ng_prefs_mtx", key, buf);
}

void ng_prefs_set_string(const char *key, const char *val) {
    kv_set(&g_prefs_store, DATA_PATH "save/prefs.kv", "ng_prefs_mtx", key, val ? val : "");
}
