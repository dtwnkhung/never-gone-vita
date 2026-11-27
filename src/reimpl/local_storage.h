#ifndef NG_LOCAL_STORAGE_H
#define NG_LOCAL_STORAGE_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define NG_KV_MAX_ENTRIES 512
#define NG_KV_KEY_MAX     128
#define NG_KV_VAL_MAX     2048

/* Persistent KV store for Cocos2dxLocalStorage (localstorage.kv) */
int  local_storage_init(const char *db_name, const char *table_name);
void local_storage_destroy(void);
void local_storage_set_item(const char *key, const char *value);
int  local_storage_get_item(const char *key, char *out_buf, size_t out_sz);
void local_storage_remove_item(const char *key);

/* Persistent SharedPreferences KV store for Cocos2dxHelper / CCUserDefault (prefs.kv) */
void   ng_prefs_init(void);
void   ng_prefs_flush(void);
int    ng_prefs_get_bool(const char *key, int def_val);
int    ng_prefs_get_int(const char *key, int def_val);
float  ng_prefs_get_float(const char *key, float def_val);
double ng_prefs_get_double(const char *key, double def_val);
int    ng_prefs_get_string(const char *key, const char *def_val, char *out, size_t out_sz);
void   ng_prefs_set_bool(const char *key, int val);
void   ng_prefs_set_int(const char *key, int val);
void   ng_prefs_set_float(const char *key, float val);
void   ng_prefs_set_double(const char *key, double val);
void   ng_prefs_set_string(const char *key, const char *val);

#ifdef __cplusplus
}
#endif

#endif /* NG_LOCAL_STORAGE_H */
