/*
 * so_util.h — Dual-SO Android ELF32 loader for Never Gone PS Vita (kubridge RWX).
 * Supports libffmpeg.so + libcocos2dcpp.so with SHA-256 verification, DT_NEEDED
 * basename normalization, and preimage-verified ARM __kuser_* patching.
 * Derived from Andy Nguyen / Rinnegatamante so_util (MIT license).
 */
#ifndef NG_SO_UTIL_H
#define NG_SO_UTIL_H

#include <stddef.h>
#include <stdint.h>
#include <psp2common/types.h>
#include <elf.h>

#ifdef __cplusplus
extern "C" {
#endif

#define MAX_DATA_SEG 4

#define NG_FFMPEG_SO_SIZE   14712492u
#define NG_FFMPEG_SO_SHA256 "f5e8392d27b182671be5070bc7aa5772a8b19711af222833651faf8516eacdde"

#define NG_COCOS_SO_SIZE    9684428u
#define NG_COCOS_SO_SHA256  "94b1ef6a9469e261183ac08199c5b0eb65c0c40b81918ca097bd32920828eb5e"

typedef struct so_module {
    struct so_module *next;

    SceUID    reserve_blockid;
    uintptr_t reserve_base;
    size_t    reserve_size;

    uintptr_t patch_base, patch_head;
    size_t    patch_size;

    uintptr_t text_base;
    size_t    text_size;

    uintptr_t load_addr;
    uintptr_t data_base[MAX_DATA_SEG];
    size_t    data_size[MAX_DATA_SEG];
    int       n_data;

    uintptr_t exidx_base;
    size_t    exidx_size;

    Elf32_Dyn *dynamic;
    Elf32_Sym *dynsym;
    Elf32_Rel *reldyn;
    Elf32_Rel *relplt;

    void (**init_array)(void);
    void (**fini_array)(void);
    uint32_t *hash;

    uint32_t num_dynamic;
    uint32_t num_dynsym;
    uint32_t num_reldyn;
    uint32_t num_relplt;
    uint32_t num_init_array;
    uint32_t num_fini_array;

    char *soname;
    char *dynstr;
    char  name_buf[64];
} so_module;

typedef struct {
    uintptr_t addr;
    uintptr_t thumb_addr;
    uint32_t  orig_instr[2];
    uint32_t  patch_instr[2];
} so_hook;

typedef struct {
    const char *symbol;
    uintptr_t   func;
} so_default_dynlib;

int        so_file_load(so_module *mod, const char *filename, uintptr_t preferred_addr);
int        so_file_load_verified(so_module *mod, const char *filename, uintptr_t preferred_addr,
                                 size_t expected_size, const char *expected_sha256_hex);
int        so_relocate(const so_module *mod);
int        so_resolve(const so_module *mod, const so_default_dynlib *default_dynlib,
                      int size_default_dynlib, int default_dynlib_only);
void       so_flush_caches(const so_module *mod);
void       so_initialize(const so_module *mod);
void       so_finalize(const so_module *mod);
uintptr_t  so_symbol(const so_module *mod, const char *symbol);
so_module *so_find_module(const char *name);
so_module *so_find_module_by_addr(uintptr_t addr);
so_hook    hook_addr(uintptr_t addr, uintptr_t dst);
so_hook    hook_addr_checked(uintptr_t addr, uintptr_t dst,
                             const uint8_t *expected_bytes, size_t expected_len,
                             const char *name);
int        patch_u32_checked(uintptr_t addr, uint32_t expected, uint32_t replacement, const char *name);

/* Preimage-verified __kuser_memory_barrier / __kuser_cmpxchg patchers (66 total sites) */
int so_apply_kuser_patches_ffmpeg(const so_module *mod);
int so_apply_kuser_patches_cocos(const so_module *mod);
int so_apply_perf_patches_cocos(const so_module *mod);

#ifdef __cplusplus
}
#endif

#endif /* NG_SO_UTIL_H */
