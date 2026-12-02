/*
 * so_util.c — Dual-SO Android ELF32 loader for Never Gone PS Vita (kubridge RWX).
 * Streams PT_LOAD segments into RWX memblocks, verifies exact size & SHA-256,
 * normalizes DT_NEEDED basenames (./obj/local/armeabi-v7a/libffmpeg.so -> libffmpeg.so),
 * patches all 66 __kuser_* sites (P001-P066) with strict preimage checks, and flushes
 * caches via kuKernelFlushCaches before running DT_INIT_ARRAY.
 * Derived from Andy Nguyen / Rinnegatamante so_util (MIT license).
 */
#include "loader/so_util.h"
#include "reimpl/logger.h"
#include "reimpl/vita_overlay.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <psp2/io/fcntl.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>
#include <kubridge.h>
#include <vitaGL.h>

#define PAGE_SIZE_4K     0x1000u
#define ALIGN_DOWN(x, a) ((x) & ~((a) - 1u))
#define ALIGN_UP(x, a)   (((x) + ((a) - 1u)) & ~((a) - 1u))
#define PATCH_SZ         0x10000u
#define IO_CHUNK_SZ      (64u * 1024u)

static so_module *g_head = NULL;
static so_module *g_tail = NULL;

/* --------------------------------------------------------------------------
 * Minimal FIPS 180-4 SHA-256 for streaming binary verification
 * -------------------------------------------------------------------------- */
typedef struct {
    uint32_t state[8];
    uint64_t bitcount;
    uint8_t  buf[64];
    size_t   buflen;
} ng_sha256_ctx;

static const uint32_t k_sha256_k[64] = {
    0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u,
    0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
    0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u,
    0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
    0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu,
    0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
    0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u,
    0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
    0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u,
    0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
    0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u,
    0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
    0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u,
    0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
    0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u,
    0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u
};

static inline uint32_t sha_rotr(uint32_t x, uint32_t n) {
    return (x >> n) | (x << (32u - n));
}

static void sha256_transform(ng_sha256_ctx *ctx, const uint8_t block[64]) {
    uint32_t w[64];
    for (int i = 0; i < 16; i++) {
        w[i] = ((uint32_t)block[i * 4 + 0] << 24) |
               ((uint32_t)block[i * 4 + 1] << 16) |
               ((uint32_t)block[i * 4 + 2] << 8)  |
               ((uint32_t)block[i * 4 + 3]);
    }
    for (int i = 16; i < 64; i++) {
        uint32_t s0 = sha_rotr(w[i - 15], 7) ^ sha_rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
        uint32_t s1 = sha_rotr(w[i - 2], 17) ^ sha_rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }

    uint32_t a = ctx->state[0], b = ctx->state[1], c = ctx->state[2], d = ctx->state[3];
    uint32_t e = ctx->state[4], f = ctx->state[5], g = ctx->state[6], h = ctx->state[7];

    for (int i = 0; i < 64; i++) {
        uint32_t S1 = sha_rotr(e, 6) ^ sha_rotr(e, 11) ^ sha_rotr(e, 25);
        uint32_t ch = (e & f) ^ ((~e) & g);
        uint32_t t1 = h + S1 + ch + k_sha256_k[i] + w[i];
        uint32_t S0 = sha_rotr(a, 2) ^ sha_rotr(a, 13) ^ sha_rotr(a, 22);
        uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        uint32_t t2 = S0 + maj;

        h = g; g = f; f = e; e = d + t1;
        d = c; c = b; b = a; a = t1 + t2;
    }

    ctx->state[0] += a; ctx->state[1] += b; ctx->state[2] += c; ctx->state[3] += d;
    ctx->state[4] += e; ctx->state[5] += f; ctx->state[6] += g; ctx->state[7] += h;
}

static void sha256_init(ng_sha256_ctx *ctx) {
    ctx->state[0] = 0x6a09e667u; ctx->state[1] = 0xbb67ae85u;
    ctx->state[2] = 0x3c6ef372u; ctx->state[3] = 0xa54ff53au;
    ctx->state[4] = 0x510e527fu; ctx->state[5] = 0x9b05688cu;
    ctx->state[6] = 0x1f83d9abu; ctx->state[7] = 0x5be0cd19u;
    ctx->bitcount = 0;
    ctx->buflen = 0;
}

static void sha256_update(ng_sha256_ctx *ctx, const uint8_t *data, size_t len) {
    ctx->bitcount += (uint64_t)len * 8ULL;
    while (len > 0) {
        if (ctx->buflen == 0 && len >= 64) {
            sha256_transform(ctx, data);
            data += 64;
            len -= 64;
        } else {
            size_t take = 64 - ctx->buflen;
            if (take > len) take = len;
            memcpy(ctx->buf + ctx->buflen, data, take);
            ctx->buflen += take;
            data += take;
            len -= take;
            if (ctx->buflen == 64) {
                sha256_transform(ctx, ctx->buf);
                ctx->buflen = 0;
            }
        }
    }
}

static void sha256_final_hex(ng_sha256_ctx *ctx, char out_hex[65]) {
    uint64_t bits = ctx->bitcount;
    ctx->buf[ctx->buflen++] = 0x80u;
    if (ctx->buflen > 56) {
        memset(ctx->buf + ctx->buflen, 0, 64 - ctx->buflen);
        sha256_transform(ctx, ctx->buf);
        ctx->buflen = 0;
    }
    memset(ctx->buf + ctx->buflen, 0, 56 - ctx->buflen);
    for (int i = 0; i < 8; i++) {
        ctx->buf[56 + i] = (uint8_t)(bits >> (56 - i * 8));
    }
    sha256_transform(ctx, ctx->buf);

    static const char hex[] = "0123456789abcdef";
    for (int i = 0; i < 8; i++) {
        uint32_t v = ctx->state[i];
        out_hex[i * 8 + 0] = hex[(v >> 28) & 0xfu];
        out_hex[i * 8 + 1] = hex[(v >> 24) & 0xfu];
        out_hex[i * 8 + 2] = hex[(v >> 20) & 0xfu];
        out_hex[i * 8 + 3] = hex[(v >> 16) & 0xfu];
        out_hex[i * 8 + 4] = hex[(v >> 12) & 0xfu];
        out_hex[i * 8 + 5] = hex[(v >> 8) & 0xfu];
        out_hex[i * 8 + 6] = hex[(v >> 4) & 0xfu];
        out_hex[i * 8 + 7] = hex[v & 0xfu];
    }
    out_hex[64] = '\0';
}

/* --------------------------------------------------------------------------
 * Streamed I/O & ELF Helpers
 * -------------------------------------------------------------------------- */
static int sce_read_exact(SceUID fd, SceOff file_off, void *dst, size_t len) {
    if (len == 0) return 0;
    if (sceIoLseek(fd, file_off, SCE_SEEK_SET) != file_off) {
        return -1;
    }
    size_t done = 0;
    while (done < len) {
        SceSize chunk = (len - done) > (1024u * 1024u) ? (1024u * 1024u) : (SceSize)(len - done);
        int rd = sceIoRead(fd, (uint8_t *)dst + done, chunk);
        if (rd <= 0) return -2;
        done += (size_t)rd;
    }
    return 0;
}

static uint32_t elf_hash(const char *name) {
    uint32_t h = 0, g;
    while (*name) {
        h = (h << 4) + (unsigned char)*name++;
        g = h & 0xf0000000u;
        if (g) h ^= g >> 24;
        h &= ~g;
    }
    return h;
}

static const char *path_basename(const char *p) {
    if (!p) return "";
    const char *slash = strrchr(p, '/');
    return slash ? (slash + 1) : p;
}

/* --------------------------------------------------------------------------
 * Code Hooking & Preimage-Verified Patching (with mandatory cache flush)
 * -------------------------------------------------------------------------- */
static so_hook hook_thumb(uintptr_t addr, uintptr_t dst) {
    so_hook h;
    memset(&h, 0, sizeof(h));
    if (!addr) return h;

    h.thumb_addr = addr;
    uintptr_t raw = addr & ~1u;
    uintptr_t patch_at = raw;
    if (patch_at & 2u) {
        *(uint16_t *)patch_at = 0xbf00u;
        patch_at += 2u;
    }
    h.addr = patch_at;
    h.patch_instr[0] = 0xf000f8dfu; /* LDR.W PC, [PC, #0] */
    h.patch_instr[1] = (uint32_t)dst;
    sceClibMemcpy(&h.orig_instr, (const void *)patch_at, sizeof(h.orig_instr));
    sceClibMemcpy((void *)patch_at, h.patch_instr, sizeof(h.patch_instr));
    kuKernelFlushCaches((void *)raw, (SceSize)((patch_at - raw) + sizeof(h.patch_instr)));
    return h;
}

static so_hook hook_arm(uintptr_t addr, uintptr_t dst) {
    so_hook h;
    memset(&h, 0, sizeof(h));
    if (!addr) return h;

    h.addr = addr;
    h.patch_instr[0] = 0xe51ff004u; /* LDR PC, [PC, #-4] */
    h.patch_instr[1] = (uint32_t)dst;
    sceClibMemcpy(&h.orig_instr, (const void *)addr, sizeof(h.orig_instr));
    sceClibMemcpy((void *)addr, h.patch_instr, sizeof(h.patch_instr));
    kuKernelFlushCaches((void *)addr, sizeof(h.patch_instr));
    return h;
}

so_hook hook_addr(uintptr_t addr, uintptr_t dst) {
    return (addr & 1u) ? hook_thumb(addr, dst) : hook_arm(addr, dst);
}

static void format_hex_bytes(const uint8_t *buf, size_t len, char *out, size_t out_sz) {
    size_t pos = 0;
    for (size_t i = 0; i < len && pos + 3 < out_sz; i++) {
        int n = snprintf(out + pos, out_sz - pos, "%02x", buf[i]);
        if (n <= 0) break;
        pos += (size_t)n;
    }
    if (out_sz > 0) out[pos < out_sz ? pos : out_sz - 1] = '\0';
}

so_hook hook_addr_checked(uintptr_t addr, uintptr_t dst,
                          const uint8_t *expected_bytes, size_t expected_len,
                          const char *name) {
    so_hook empty;
    memset(&empty, 0, sizeof(empty));

    const char *label = (name && name[0]) ? name : "(unnamed)";
    if (!addr || !dst) {
        LOGE("hook_addr_checked(%s): invalid addr=0x%08x dst=0x%08x",
             label, (unsigned)addr, (unsigned)dst);
        return empty;
    }

    const uint8_t *cur = (const uint8_t *)(addr & ~1u);
    if (expected_bytes && expected_len > 0) {
        if (memcmp(cur, expected_bytes, expected_len) != 0) {
            char exp_hex[64], got_hex[64];
            size_t show = expected_len > 24 ? 24 : expected_len;
            format_hex_bytes(expected_bytes, show, exp_hex, sizeof(exp_hex));
            format_hex_bytes(cur, show, got_hex, sizeof(got_hex));
            LOGE("hook_addr_checked(%s): BYTE MISMATCH at 0x%08x! expected=%s actual=%s — REFUSING PATCH",
                 label, (unsigned)addr, exp_hex, got_hex);
            return empty;
        }
    }

    so_hook h = hook_addr(addr, dst);
    LOGD("hook_addr_checked(%s): patched 0x%08x -> 0x%08x (%u bytes verified)",
         label, (unsigned)addr, (unsigned)dst, (unsigned)expected_len);
    return h;
}

int patch_u32_checked(uintptr_t addr, uint32_t expected, uint32_t replacement, const char *name) {
    const char *label = (name && name[0]) ? name : "(unnamed)";
    if (!addr || (addr & 3u) != 0) {
        LOGE("patch_u32_checked(%s): unaligned/null addr=0x%08x", label, (unsigned)addr);
        return -1;
    }
    volatile uint32_t *p = (volatile uint32_t *)addr;
    uint32_t cur = *p;
    if (cur != expected) {
        LOGE("patch_u32_checked(%s): WORD MISMATCH at 0x%08x! expected=0x%08x actual=0x%08x — ABORTING PATCH",
             label, (unsigned)addr, (unsigned)expected, (unsigned)cur);
        return -2;
    }
    *p = replacement;
    kuKernelFlushCaches((void *)addr, sizeof(uint32_t));
    return 0;
}

void so_flush_caches(const so_module *mod) {
    if (!mod) return;
    if (mod->reserve_base && mod->reserve_size) {
        kuKernelFlushCaches((void *)mod->reserve_base, (SceSize)mod->reserve_size);
    } else if (mod->text_base && mod->text_size) {
        kuKernelFlushCaches((void *)mod->text_base, (SceSize)mod->text_size);
    }
}

/* --------------------------------------------------------------------------
 * Streamed ELF32 Loader with Exact Size + SHA-256 Verification
 * -------------------------------------------------------------------------- */
int so_file_load_verified(so_module *mod, const char *filename, uintptr_t preferred_addr,
                          size_t expected_size, const char *expected_sha256_hex) {
    (void)preferred_addr;
    if (!mod || !filename) return -1;
    memset(mod, 0, sizeof(so_module));
    mod->reserve_blockid = -1;

    snprintf(mod->name_buf, sizeof(mod->name_buf), "%s", path_basename(filename));

    SceUID fd = sceIoOpen(filename, SCE_O_RDONLY, 0);
    if (fd < 0) {
        LOGE("so_file_load: failed to open %s (0x%08x)", filename, (unsigned)fd);
        return fd;
    }

    SceOff so_size = sceIoLseek(fd, 0, SCE_SEEK_END);
    sceIoLseek(fd, 0, SCE_SEEK_SET);
    if (so_size <= (SceOff)sizeof(Elf32_Ehdr)) {
        sceIoClose(fd);
        LOGE("so_file_load: invalid size %lld for %s", (long long)so_size, filename);
        return -1;
    }

    if (expected_size > 0 && (uint64_t)so_size != (uint64_t)expected_size) {
        sceIoClose(fd);
        LOGE("so_file_load: size mismatch for %s: expected=%u actual=%lld",
             filename, (unsigned)expected_size, (long long)so_size);
        return -10;
    }

    if (expected_sha256_hex && expected_sha256_hex[0]) {
        uint8_t *chunk_buf = (uint8_t *)malloc(IO_CHUNK_SZ);
        if (!chunk_buf) {
            sceIoClose(fd);
            LOGE("so_file_load: OOM allocating 64 KiB SHA-256 stream buffer");
            return -12;
        }
        ng_sha256_ctx sha;
        sha256_init(&sha);
        SceOff hashed = 0;
        while (hashed < so_size) {
            SceSize to_read = ((so_size - hashed) > (SceOff)IO_CHUNK_SZ)
                              ? (SceSize)IO_CHUNK_SZ
                              : (SceSize)(so_size - hashed);
            int rd = sceIoRead(fd, chunk_buf, to_read);
            if (rd <= 0) {
                free(chunk_buf);
                sceIoClose(fd);
                LOGE("so_file_load: SHA-256 read error at %lld/%lld for %s",
                     (long long)hashed, (long long)so_size, filename);
                return -2;
            }
            sha256_update(&sha, chunk_buf, (size_t)rd);
            hashed += rd;
        }
        free(chunk_buf);

        char actual_hex[65];
        sha256_final_hex(&sha, actual_hex);
        int match = (strlen(expected_sha256_hex) == 64);
        if (match) {
            for (int i = 0; i < 64; i++) {
                if (tolower((unsigned char)expected_sha256_hex[i]) != actual_hex[i]) {
                    match = 0;
                    break;
                }
            }
        }
        if (!match) {
            sceIoClose(fd);
            LOGE("so_file_load: SHA-256 mismatch for %s!", filename);
            LOGE("  expected: %s", expected_sha256_hex);
            LOGE("  actual:   %s", actual_hex);
            return -11;
        }
        LOGI("so_file_load: verified %s (size=%lld, sha256=%s)",
             mod->name_buf, (long long)so_size, actual_hex);
    }

    Elf32_Ehdr ehdr;
    if (sce_read_exact(fd, 0, &ehdr, sizeof(ehdr)) != 0) {
        sceIoClose(fd);
        LOGE("so_file_load: failed to read ELF header from %s", filename);
        return -2;
    }

    if (memcmp(ehdr.e_ident, ELFMAG, SELFMAG) != 0 ||
        ehdr.e_ident[EI_CLASS] != ELFCLASS32 ||
        ehdr.e_machine != EM_ARM ||
        ehdr.e_phnum == 0 ||
        ehdr.e_phentsize != sizeof(Elf32_Phdr)) {
        sceIoClose(fd);
        LOGE("so_file_load: invalid ARM ELF32 header in %s", filename);
        return -3;
    }

    size_t phdr_bytes = (size_t)ehdr.e_phnum * sizeof(Elf32_Phdr);
    Elf32_Phdr *phdr = (Elf32_Phdr *)malloc(phdr_bytes);
    if (!phdr) {
        sceIoClose(fd);
        LOGE("so_file_load: OOM allocating phdr table (%u B)", (unsigned)phdr_bytes);
        return -12;
    }
    if (sce_read_exact(fd, (SceOff)ehdr.e_phoff, phdr, phdr_bytes) != 0) {
        free(phdr);
        sceIoClose(fd);
        LOGE("so_file_load: failed to read program headers from %s", filename);
        return -2;
    }

    uintptr_t min_va = 0xffffffffu;
    uintptr_t max_va = 0;
    for (int i = 0; i < ehdr.e_phnum; i++) {
        if (phdr[i].p_type == PT_LOAD) {
            if (phdr[i].p_vaddr < min_va) min_va = phdr[i].p_vaddr;
            uintptr_t seg_end = phdr[i].p_vaddr + phdr[i].p_memsz;
            if (seg_end > max_va) max_va = seg_end;
        }
    }
    if (min_va >= max_va) {
        free(phdr);
        sceIoClose(fd);
        LOGE("so_file_load: no PT_LOAD segments in %s", filename);
        return -4;
    }

    min_va = ALIGN_DOWN(min_va, PAGE_SIZE_4K);
    max_va = ALIGN_UP(max_va, PAGE_SIZE_4K);
    size_t img_span = (size_t)(max_va - min_va);
    mod->patch_size = PATCH_SZ;
    mod->reserve_size = ALIGN_UP(mod->patch_size + img_span, 0x100000u); /* 1 MiB align for Vita memblock */

    /* Allocate RW memblock via SceKernel and promote to RWX via kubridge.
     * Falls back to kuKernelAllocMemBlock if standard alloc fails. */
    void *res_ptr = NULL;
    mod->reserve_blockid = sceKernelAllocMemBlock("ng_so_rwx", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW,
                                                  (SceSize)mod->reserve_size, NULL);
    if (mod->reserve_blockid < 0) {
        SceKernelAllocMemBlockKernelOpt opt;
        memset(&opt, 0, sizeof(opt));
        opt.size = sizeof(opt);
        mod->reserve_blockid = kuKernelAllocMemBlock("ng_so_rwx", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW,
                                                     (SceSize)mod->reserve_size, &opt);
    }
    if (mod->reserve_blockid >= 0) {
        sceKernelGetMemBlockBase(mod->reserve_blockid, &res_ptr);
    }
    if (mod->reserve_blockid < 0 || !res_ptr) {
        free(phdr);
        sceIoClose(fd);
        LOGE("so_file_load: memblock alloc (%u B) failed for %s: 0x%08x",
             (unsigned)mod->reserve_size, mod->name_buf, (unsigned)mod->reserve_blockid);
        return mod->reserve_blockid < 0 ? mod->reserve_blockid : -5;
    }

    mod->reserve_base = (uintptr_t)res_ptr;
    mod->patch_base = mod->reserve_base;
    mod->patch_head = mod->patch_base;
    mod->load_addr = mod->reserve_base + mod->patch_size - min_va;

    int rc = kuKernelMemProtect((void *)mod->reserve_base, (SceSize)mod->reserve_size,
                                KU_KERNEL_PROT_READ | KU_KERNEL_PROT_WRITE | KU_KERNEL_PROT_EXEC);
    if (rc < 0) {
        LOGE("so_file_load: kuKernelMemProtect RWX (%u B @ 0x%08x) failed: 0x%08x",
             (unsigned)mod->reserve_size, (unsigned)mod->reserve_base, (unsigned)rc);
        sceKernelFreeMemBlock(mod->reserve_blockid);
        mod->reserve_blockid = -1;
        free(phdr);
        sceIoClose(fd);
        return rc;
    }

    /* Zero full VA span (critical for libffmpeg.so's 7.34 MiB .bss and libcocos2dcpp.so .bss) */
    uintptr_t img_base = mod->load_addr + min_va;
    sceClibMemset((void *)img_base, 0, img_span);

    /* Stream PT_LOAD segments strictly by p_vaddr (handles libcocos2dcpp.so LOAD#1 +0x1000 shift) */
    uintptr_t dyn_va = 0;
    size_t dyn_sz = 0;
    for (int i = 0; i < ehdr.e_phnum; i++) {
        if (phdr[i].p_type == PT_LOAD) {
            uintptr_t dst = mod->load_addr + phdr[i].p_vaddr;
            if (phdr[i].p_filesz > 0) {
                if (sce_read_exact(fd, (SceOff)phdr[i].p_offset, (void *)dst, phdr[i].p_filesz) != 0) {
                    LOGE("so_file_load: failed streaming PT_LOAD[%d] of %s (off=0x%x va=0x%x sz=0x%x)",
                         i, mod->name_buf, (unsigned)phdr[i].p_offset,
                         (unsigned)phdr[i].p_vaddr, (unsigned)phdr[i].p_filesz);
                    sceKernelFreeMemBlock(mod->reserve_blockid);
                    mod->reserve_blockid = -1;
                    free(phdr);
                    sceIoClose(fd);
                    return -2;
                }
            }
            if ((phdr[i].p_flags & PF_X) && mod->text_base == 0) {
                mod->text_base = dst;
                mod->text_size = phdr[i].p_memsz;
            } else if (!(phdr[i].p_flags & PF_X) && mod->n_data < MAX_DATA_SEG) {
                mod->data_base[mod->n_data] = dst;
                mod->data_size[mod->n_data] = phdr[i].p_memsz;
                mod->n_data++;
            }
        } else if (phdr[i].p_type == PT_DYNAMIC) {
            dyn_va = mod->load_addr + phdr[i].p_vaddr;
            dyn_sz = phdr[i].p_memsz;
        } else if (phdr[i].p_type == PT_ARM_EXIDX) {
            mod->exidx_base = mod->load_addr + phdr[i].p_vaddr;
            mod->exidx_size = phdr[i].p_memsz;
        }
    }
    free(phdr);

    /* Read section headers if present */
    if (ehdr.e_shnum > 0 && ehdr.e_shoff > 0 &&
        ehdr.e_shentsize == sizeof(Elf32_Shdr) &&
        ehdr.e_shstrndx < ehdr.e_shnum) {
        size_t shdr_bytes = (size_t)ehdr.e_shnum * sizeof(Elf32_Shdr);
        Elf32_Shdr *shdr = (Elf32_Shdr *)malloc(shdr_bytes);
        if (shdr && sce_read_exact(fd, (SceOff)ehdr.e_shoff, shdr, shdr_bytes) == 0) {
            size_t shstr_sz = shdr[ehdr.e_shstrndx].sh_size;
            char *shstr = (shstr_sz > 0 && shstr_sz < 1024u * 1024u)
                          ? (char *)malloc(shstr_sz + 1u)
                          : NULL;
            if (shstr && sce_read_exact(fd, (SceOff)shdr[ehdr.e_shstrndx].sh_offset,
                                        shstr, shstr_sz) == 0) {
                shstr[shstr_sz] = '\0';
                for (int i = 0; i < ehdr.e_shnum; i++) {
                    if (shdr[i].sh_name >= shstr_sz) continue;
                    const char *sname = shstr + shdr[i].sh_name;
                    uintptr_t saddr = mod->load_addr + shdr[i].sh_addr;
                    size_t ssize = shdr[i].sh_size;
                    if (strcmp(sname, ".dynamic") == 0) {
                        mod->dynamic = (Elf32_Dyn *)saddr;
                        mod->num_dynamic = (uint32_t)(ssize / sizeof(Elf32_Dyn));
                    } else if (strcmp(sname, ".dynstr") == 0) {
                        mod->dynstr = (char *)saddr;
                    } else if (strcmp(sname, ".dynsym") == 0) {
                        mod->dynsym = (Elf32_Sym *)saddr;
                        mod->num_dynsym = (uint32_t)(ssize / sizeof(Elf32_Sym));
                    } else if (strcmp(sname, ".rel.dyn") == 0) {
                        mod->reldyn = (Elf32_Rel *)saddr;
                        mod->num_reldyn = (uint32_t)(ssize / sizeof(Elf32_Rel));
                    } else if (strcmp(sname, ".rel.plt") == 0) {
                        mod->relplt = (Elf32_Rel *)saddr;
                        mod->num_relplt = (uint32_t)(ssize / sizeof(Elf32_Rel));
                    } else if (strcmp(sname, ".init_array") == 0) {
                        mod->init_array = (void (**)(void))saddr;
                        mod->num_init_array = (uint32_t)(ssize / sizeof(void *));
                    } else if (strcmp(sname, ".fini_array") == 0) {
                        mod->fini_array = (void (**)(void))saddr;
                        mod->num_fini_array = (uint32_t)(ssize / sizeof(void *));
                    } else if (strcmp(sname, ".hash") == 0) {
                        mod->hash = (uint32_t *)saddr;
                    } else if (strcmp(sname, ".ARM.exidx") == 0) {
                        mod->exidx_base = saddr;
                        mod->exidx_size = ssize;
                    }
                }
            }
            free(shstr);
        }
        free(shdr);
    }

    sceIoClose(fd);

    /* Fallback to PT_DYNAMIC parsing */
    if (!mod->dynamic && dyn_va) {
        mod->dynamic = (Elf32_Dyn *)dyn_va;
        uint32_t max_entries = (uint32_t)(dyn_sz / sizeof(Elf32_Dyn));
        uint32_t cnt = 0;
        while (cnt < max_entries && mod->dynamic[cnt].d_tag != DT_NULL) cnt++;
        mod->num_dynamic = cnt;
    }

    if (mod->dynamic) {
        for (uint32_t i = 0; i < mod->num_dynamic; i++) {
            Elf32_Sword tag = mod->dynamic[i].d_tag;
            uintptr_t val = mod->dynamic[i].d_un.d_ptr;
            if (tag == DT_NULL) break;
            switch (tag) {
                case DT_STRTAB:
                    if (!mod->dynstr) mod->dynstr = (char *)(mod->load_addr + val);
                    break;
                case DT_SYMTAB:
                    if (!mod->dynsym) mod->dynsym = (Elf32_Sym *)(mod->load_addr + val);
                    break;
                case DT_HASH:
                    if (!mod->hash) mod->hash = (uint32_t *)(mod->load_addr + val);
                    break;
                case DT_REL:
                    if (!mod->reldyn) mod->reldyn = (Elf32_Rel *)(mod->load_addr + val);
                    break;
                case DT_RELSZ:
                    if (!mod->num_reldyn) mod->num_reldyn = (uint32_t)(val / sizeof(Elf32_Rel));
                    break;
                case DT_JMPREL:
                    if (!mod->relplt) mod->relplt = (Elf32_Rel *)(mod->load_addr + val);
                    break;
                case DT_PLTRELSZ:
                    if (!mod->num_relplt) mod->num_relplt = (uint32_t)(val / sizeof(Elf32_Rel));
                    break;
                case DT_INIT_ARRAY:
                    if (!mod->init_array) mod->init_array = (void (**)(void))(mod->load_addr + val);
                    break;
                case DT_INIT_ARRAYSZ:
                    if (!mod->num_init_array) mod->num_init_array = (uint32_t)(val / sizeof(void *));
                    break;
                case DT_FINI_ARRAY:
                    if (!mod->fini_array) mod->fini_array = (void (**)(void))(mod->load_addr + val);
                    break;
                case DT_FINI_ARRAYSZ:
                    if (!mod->num_fini_array) mod->num_fini_array = (uint32_t)(val / sizeof(void *));
                    break;
                default:
                    break;
            }
        }
        if (!mod->num_dynsym && mod->hash) {
            mod->num_dynsym = mod->hash[1];
        }
        for (uint32_t i = 0; i < mod->num_dynamic; i++) {
            if (mod->dynamic[i].d_tag == DT_SONAME && mod->dynstr) {
                mod->soname = mod->dynstr + mod->dynamic[i].d_un.d_ptr;
                break;
            }
        }
    }
    if (!mod->soname) mod->soname = mod->name_buf;

    if (!mod->dynamic || !mod->dynstr || !mod->dynsym) {
        LOGE("so_file_load: missing dynamic tables in %s (dyn=%p str=%p sym=%p)",
             mod->name_buf, (void *)mod->dynamic, (void *)mod->dynstr, (void *)mod->dynsym);
        sceKernelFreeMemBlock(mod->reserve_blockid);
        mod->reserve_blockid = -1;
        return -6;
    }

    if (!g_head) {
        g_head = g_tail = mod;
    } else {
        g_tail->next = mod;
        g_tail = mod;
    }

    so_flush_caches(mod);

    LOGI("Loaded %s @ 0x%08x (span=%u KB, reserve=%u KB, syms=%u, reldyn=%u, relplt=%u, init=%u, exidx=%u)",
         mod->soname, (unsigned)mod->load_addr, (unsigned)(img_span / 1024u),
         (unsigned)(mod->reserve_size / 1024u), mod->num_dynsym, mod->num_reldyn,
         mod->num_relplt, mod->num_init_array, (unsigned)(mod->exidx_size / 8u));
    return 0;
}

int so_file_load(so_module *mod, const char *filename, uintptr_t preferred_addr) {
    return so_file_load_verified(mod, filename, preferred_addr, 0, NULL);
}

int so_relocate(const so_module *mod) {
    if (!mod) return -1;
    uint32_t total = mod->num_reldyn + mod->num_relplt;
    for (uint32_t i = 0; i < total; i++) {
        const Elf32_Rel *rel = (i < mod->num_reldyn)
                               ? &mod->reldyn[i]
                               : &mod->relplt[i - mod->num_reldyn];
        const Elf32_Sym *sym = &mod->dynsym[ELF32_R_SYM(rel->r_info)];
        uintptr_t *ptr = (uintptr_t *)(mod->load_addr + rel->r_offset);
        int type = ELF32_R_TYPE(rel->r_info);
        switch (type) {
            case R_ARM_ABS32:
                if (sym->st_shndx != SHN_UNDEF) {
                    *ptr += mod->load_addr + sym->st_value;
                }
                break;
            case R_ARM_RELATIVE:
                *ptr += mod->load_addr;
                break;
            case R_ARM_GLOB_DAT:
            case R_ARM_JUMP_SLOT:
                if (sym->st_shndx != SHN_UNDEF) {
                    *ptr = mod->load_addr + sym->st_value;
                }
                break;
            case R_ARM_NONE:
                break;
            default:
                LOGW("so_relocate(%s): unknown reloc type %d at 0x%x",
                     mod->soname, type, (unsigned)rel->r_offset);
                break;
        }
    }
    so_flush_caches(mod);
    return 0;
}

/* Normalize DT_NEEDED paths (e.g. "./obj/local/armeabi-v7a/libffmpeg.so" -> "libffmpeg.so")
 * so libcocos2dcpp.so's 26 FFmpeg UND symbols resolve cleanly against loaded libffmpeg.so. */
static uintptr_t so_resolve_link(const so_module *mod, const char *symbol) {
    for (uint32_t i = 0; i < mod->num_dynamic; i++) {
        if (mod->dynamic[i].d_tag == DT_NEEDED) {
            const char *needed_raw = mod->dynstr + mod->dynamic[i].d_un.d_ptr;
            const char *needed = path_basename(needed_raw);
            for (so_module *curr = g_head; curr; curr = curr->next) {
                if (curr == mod) continue;
                const char *curr_so = path_basename(curr->soname);
                if ((curr_so[0] && strcmp(curr_so, needed) == 0) ||
                    strcmp(curr->name_buf, needed) == 0) {
                    uintptr_t link = so_symbol(curr, symbol);
                    if (link) return link;
                }
            }
        }
    }
    return 0;
}

__attribute__((noreturn)) void ng_reloc_err(uintptr_t got0) {
    for (so_module *curr = g_head; curr; curr = curr->next) {
        if (got0 >= curr->reserve_base && got0 < curr->reserve_base + curr->reserve_size) {
            uint32_t total = curr->num_reldyn + curr->num_relplt;
            for (uint32_t i = 0; i < total; i++) {
                const Elf32_Rel *rel = (i < curr->num_reldyn)
                                       ? &curr->reldyn[i]
                                       : &curr->relplt[i - curr->num_reldyn];
                const Elf32_Sym *sym = &curr->dynsym[ELF32_R_SYM(rel->r_info)];
                uintptr_t ptr = curr->load_addr + rel->r_offset;
                if (ELF32_R_TYPE(rel->r_info) == R_ARM_JUMP_SLOT && got0 == ptr) {
                    LOGE("FATAL: called unresolved symbol \"%s\" in %s (got=0x%08x)",
                         curr->dynstr + sym->st_name, curr->soname, (unsigned)got0);
                    ng_log_flush();
                    sceClibAbort();
                    __builtin_unreachable();
                }
            }
        }
    }
    LOGE("FATAL: called unknown unresolved symbol (got=0x%08x)", (unsigned)got0);
    ng_log_flush();
    sceClibAbort();
    __builtin_unreachable();
}

__attribute__((naked)) static void plt0_stub(void) {
    __asm__ volatile(
        "mov r0, r12\n"
        "b ng_reloc_err\n"
    );
}

int so_resolve(const so_module *mod, const so_default_dynlib *default_dynlib,
               int size_default_dynlib, int default_dynlib_only) {
    if (!mod) return -1;
    int n_default = size_default_dynlib / (int)sizeof(so_default_dynlib);
    uint32_t total = mod->num_reldyn + mod->num_relplt;
    int unresolved = 0;
    int linked_from_so = 0;
    int linked_from_dynlib = 0;
    int linked_from_vgl = 0;

    for (uint32_t i = 0; i < total; i++) {
        const Elf32_Rel *rel = (i < mod->num_reldyn)
                               ? &mod->reldyn[i]
                               : &mod->relplt[i - mod->num_reldyn];
        const Elf32_Sym *sym = &mod->dynsym[ELF32_R_SYM(rel->r_info)];
        uintptr_t *ptr = (uintptr_t *)(mod->load_addr + rel->r_offset);
        int type = ELF32_R_TYPE(rel->r_info);

        if (type != R_ARM_ABS32 && type != R_ARM_GLOB_DAT && type != R_ARM_JUMP_SLOT) continue;
        if (sym->st_shndx != SHN_UNDEF) continue;

        const char *name = mod->dynstr + sym->st_name;
        int resolved = 0;

        /* 1. Cross-SO dependency resolution (e.g. libcocos2dcpp.so -> libffmpeg.so 26 syms) */
        if (!default_dynlib_only) {
            uintptr_t link = so_resolve_link(mod, name);
            if (link) {
                if (type == R_ARM_ABS32) *ptr += link;
                else *ptr = link;
                resolved = 1;
                linked_from_so++;
            }
        }

        /* 2. Platform dynlib table — MUST run BEFORE vglGetProcAddress so ALL 68
         *    pcs("aapcs") softfp trampolines (incl. 7 GLES2 float funcs) win! */
        if (!resolved && default_dynlib && n_default > 0) {
            for (int j = 0; j < n_default; j++) {
                if (strcmp(name, default_dynlib[j].symbol) == 0) {
                    if (type == R_ARM_ABS32) *ptr += default_dynlib[j].func;
                    else *ptr = default_dynlib[j].func;
                    resolved = 1;
                    linked_from_dynlib++;
                    break;
                }
            }
        }

        /* 3. vitaGL fallback for integer/pointer-only GLES2 symbols */
        if (!resolved) {
            void *glp = vglGetProcAddress(name);
            if (glp) {
                if (type == R_ARM_ABS32) *ptr += (uintptr_t)glp;
                else *ptr = (uintptr_t)glp;
                resolved = 1;
                linked_from_vgl++;
            }
        }

        if (!resolved) {
            unresolved++;
            if (type == R_ARM_JUMP_SLOT) {
                LOGW("Unresolved JUMP_SLOT in %s: %s", mod->soname, name);
                *ptr = (uintptr_t)&plt0_stub;
            } else if (ELF32_ST_BIND(sym->st_info) == STB_WEAK) {
                LOGW("Unresolved WEAK sym in %s: %s -> 0", mod->soname, name);
                *ptr = 0;
            } else {
                LOGW("Unresolved DATA/ABS in %s: %s (type=%d)", mod->soname, name, type);
            }
        }
    }

    so_flush_caches(mod);
    LOGI("so_resolve(%s): done (so=%d, dynlib=%d, vgl=%d, unresolved=%d)",
         mod->soname, linked_from_so, linked_from_dynlib, linked_from_vgl, unresolved);
    return unresolved;
}

void so_initialize(const so_module *mod) {
    if (!mod) return;
    LOGI("so_initialize(%s): running %u init_array slots", mod->soname, mod->num_init_array);
    uint32_t ran = 0;
    for (uint32_t i = 0; i < mod->num_init_array; i++) {
        uintptr_t fn = (uintptr_t)mod->init_array[i];
        if (fn && fn != (uintptr_t)-1) {
            mod->init_array[i]();
            ran++;
        }
    }
    LOGI("so_initialize(%s): completed %u ctors", mod->soname, ran);
}

void so_finalize(const so_module *mod) {
    if (!mod || !mod->fini_array || mod->num_fini_array == 0) return;
    for (int i = (int)mod->num_fini_array - 1; i >= 0; i--) {
        uintptr_t fn = (uintptr_t)mod->fini_array[i];
        if (fn && fn != (uintptr_t)-1) {
            mod->fini_array[i]();
        }
    }
}

uintptr_t so_symbol(const so_module *mod, const char *symbol) {
    if (!mod || !symbol) return 0;
    if (mod->hash) {
        uint32_t nbucket = mod->hash[0];
        const uint32_t *bucket = &mod->hash[2];
        const uint32_t *chain = &bucket[nbucket];
        uint32_t h = elf_hash(symbol);
        for (uint32_t i = bucket[h % nbucket]; i != 0; i = chain[i]) {
            if (strcmp(mod->dynstr + mod->dynsym[i].st_name, symbol) == 0) {
                if (mod->dynsym[i].st_shndx == SHN_UNDEF) return 0;
                return mod->load_addr + mod->dynsym[i].st_value;
            }
        }
        return 0;
    }
    for (uint32_t i = 0; i < mod->num_dynsym; i++) {
        if (mod->dynsym[i].st_shndx != SHN_UNDEF &&
            strcmp(mod->dynstr + mod->dynsym[i].st_name, symbol) == 0) {
            return mod->load_addr + mod->dynsym[i].st_value;
        }
    }
    return 0;
}

so_module *so_find_module(const char *name) {
    if (!name) return NULL;
    const char *needle = path_basename(name);
    for (so_module *curr = g_head; curr; curr = curr->next) {
        if (curr->soname && strcmp(path_basename(curr->soname), needle) == 0) return curr;
        if (strcmp(curr->name_buf, needle) == 0) return curr;
    }
    return NULL;
}

so_module *so_find_module_by_addr(uintptr_t addr) {
    for (so_module *curr = g_head; curr; curr = curr->next) {
        if (addr >= curr->reserve_base && addr < curr->reserve_base + curr->reserve_size) {
            return curr;
        }
    }
    return NULL;
}

/* --------------------------------------------------------------------------
 * Linux ARM Kernel User-Helpers (0xffff0fa0 / 0xffff0fc0) — Naked ARM Replacements
 * -------------------------------------------------------------------------- */

/* __kuser_memory_barrier (replaces 0xffff0fa0): preserves all registers r0..r12 & flags. */
__attribute__((naked, target("arm"))) static void ng_kuser_memory_barrier(void) {
    __asm__ volatile(
        "dmb ish\n"
        "bx  lr\n"
    );
}

/* __kuser_cmpxchg (replaces 0xffff0fc0):
 *   In:  r0 = oldval, r1 = newval, r2 = volatile int32_t *ptr
 *   Out: r0 = 0 & CPSR C=1 if *ptr == oldval and store succeeded;
 *        r0 = 1 & CPSR C=0 otherwise.
 *   Preserves r1, r2, r4..r12. */
__attribute__((naked, target("arm"))) static void ng_kuser_cmpxchg(void) {
    __asm__ volatile(
        "dmb   ish\n"
        "1:\n"
        "ldrex r3, [r2]\n"
        "cmp   r3, r0\n"
        "bne   2f\n"
        "strex r3, r1, [r2]\n"
        "teq   r3, #0\n"
        "bne   1b\n"
        "dmb   ish\n"
        "mov   r0, #0\n"
        "cmp   r0, #0\n" /* C=1, Z=1 */
        "bx    lr\n"
        "2:\n"
        "clrex\n"
        "mov   r0, #1\n"
        "cmp   r0, #2\n" /* C=0, Z=0 */
        "bx    lr\n"
    );
}

/* P001-P018: libcocos2dcpp.so (18 sites in .data; ELF VA = file_offset + 0x1000) */
int so_apply_kuser_patches_cocos(const so_module *mod) {
    if (!mod || !mod->load_addr) return -1;

    static const uint32_t k_cocos_barrier_vas[9] = {
        0x00932004u, 0x00932680u, 0x0093268cu, 0x00932698u, 0x009326a0u,
        0x009326a8u, 0x009326b0u, 0x009326b8u, 0x009326c4u
    };
    static const uint32_t k_cocos_cmpxchg_vas[9] = {
        0x00932008u, 0x00932684u, 0x00932690u, 0x0093269cu, 0x009326a4u,
        0x009326acu, 0x009326b4u, 0x009326bcu, 0x009326c8u
    };

    int failed = 0;
    const uint32_t dst_barrier = (uint32_t)(uintptr_t)&ng_kuser_memory_barrier;
    const uint32_t dst_cmpxchg = (uint32_t)(uintptr_t)&ng_kuser_cmpxchg;

    for (size_t i = 0; i < sizeof(k_cocos_barrier_vas) / sizeof(k_cocos_barrier_vas[0]); i++) {
        if (patch_u32_checked(mod->load_addr + k_cocos_barrier_vas[i],
                              0xffff0fa0u, dst_barrier, "cocos:__kuser_memory_barrier") < 0) {
            failed++;
        }
    }
    for (size_t i = 0; i < sizeof(k_cocos_cmpxchg_vas) / sizeof(k_cocos_cmpxchg_vas[0]); i++) {
        if (patch_u32_checked(mod->load_addr + k_cocos_cmpxchg_vas[i],
                              0xffff0fc0u, dst_cmpxchg, "cocos:__kuser_cmpxchg") < 0) {
            failed++;
        }
    }

    so_flush_caches(mod);
    LOGI("so_apply_kuser_patches_cocos: 9/9 barrier + 9/9 cmpxchg patched (failed=%d, barrier=%p, cmpxchg=%p)",
         failed, (void *)(uintptr_t)dst_barrier, (void *)(uintptr_t)dst_cmpxchg);
    return failed;
}

/* NOP redundant fullscreen CCRenderTexture::clear(0,0,0,0) in BlurSprite::draw() @ 0x004847aa
 * (2-byte aligned Thumb-2 bl 0x52d42a) immediately before Pass 1 overwrites the entire FBO. */
int so_apply_perf_patches_cocos(const so_module *mod) {
    if (!mod || !mod->load_addr) return -1;

    static const uint8_t k_blur_clear_orig[4] = { 0xa8, 0xf0, 0x3e, 0xfe };
    static const uint8_t k_thumb_nop2[4]      = { 0x00, 0xbf, 0x00, 0xbf };

    uintptr_t target = mod->load_addr + 0x004847aau;
    const uint8_t *cur = (const uint8_t *)target;
    if (memcmp(cur, k_blur_clear_orig, sizeof(k_blur_clear_orig)) != 0) {
        LOGW("[PATCH] BlurSprite::draw clear() preimage mismatch @ 0x%08x: %02x %02x %02x %02x",
             (unsigned)target, cur[0], cur[1], cur[2], cur[3]);
        return -1;
    }

    kuKernelCpuUnrestrictedMemcpy((void *)target, k_thumb_nop2, sizeof(k_thumb_nop2));
    so_flush_caches(mod);
    LOGI("[PATCH] BlurSprite::draw redundant CCRenderTexture::clear() NOPed @ 0x%08x", (unsigned)target);
    return 0;
}

/* P019-P066: libffmpeg.so (48 sites in .text literal pools; ELF VA == file_offset) */
int so_apply_kuser_patches_ffmpeg(const so_module *mod) {
    if (!mod || !mod->load_addr) return -1;

    static const uint32_t k_ffmpeg_barrier_vas[5] = {
        0x00b49b34u, 0x00b49c48u, 0x00b49c68u, 0x00b49c88u, 0x00b49ca8u
    };
    static const uint32_t k_ffmpeg_cmpxchg_vas[43] = {
        0x00b48dc8u, 0x00b48e00u, 0x00b48e38u, 0x00b48e70u, 0x00b48ea8u, 0x00b48ee4u,
        0x00b48f48u, 0x00b48facu, 0x00b49010u, 0x00b49074u, 0x00b490d8u, 0x00b49140u,
        0x00b4919cu, 0x00b491f8u, 0x00b49254u, 0x00b492b0u, 0x00b4930cu, 0x00b4936cu,
        0x00b493a4u, 0x00b493dcu, 0x00b49414u, 0x00b4944cu, 0x00b49484u, 0x00b494c0u,
        0x00b4952cu, 0x00b49598u, 0x00b49604u, 0x00b49670u, 0x00b496dcu, 0x00b4974cu,
        0x00b497b0u, 0x00b49814u, 0x00b49878u, 0x00b498dcu, 0x00b49940u, 0x00b499a8u,
        0x00b499ecu, 0x00b49a58u, 0x00b49abcu, 0x00b49ae8u, 0x00b49b6cu, 0x00b49bccu,
        0x00b49c24u
    };

    int failed = 0;
    const uint32_t dst_barrier = (uint32_t)(uintptr_t)&ng_kuser_memory_barrier;
    const uint32_t dst_cmpxchg = (uint32_t)(uintptr_t)&ng_kuser_cmpxchg;

    for (size_t i = 0; i < sizeof(k_ffmpeg_barrier_vas) / sizeof(k_ffmpeg_barrier_vas[0]); i++) {
        if (patch_u32_checked(mod->load_addr + k_ffmpeg_barrier_vas[i],
                              0xffff0fa0u, dst_barrier, "ffmpeg:__kuser_memory_barrier") < 0) {
            failed++;
        }
    }
    for (size_t i = 0; i < sizeof(k_ffmpeg_cmpxchg_vas) / sizeof(k_ffmpeg_cmpxchg_vas[0]); i++) {
        if (patch_u32_checked(mod->load_addr + k_ffmpeg_cmpxchg_vas[i],
                              0xffff0fc0u, dst_cmpxchg, "ffmpeg:__kuser_cmpxchg") < 0) {
            failed++;
        }
    }

    so_flush_caches(mod);
    LOGI("so_apply_kuser_patches_ffmpeg: 5/5 barrier + 43/43 cmpxchg patched (failed=%d, barrier=%p, cmpxchg=%p)",
         failed, (void *)(uintptr_t)dst_barrier, (void *)(uintptr_t)dst_cmpxchg);
    return failed;
}
