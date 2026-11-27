#ifndef NG_BIONIC_IO_H
#define NG_BIONIC_IO_H

#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <wchar.h>
#include <dirent.h>
#include <sys/types.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Android ARM32 Bionic struct stat (natural 8-byte EABI alignment, sizeof == 104) */
typedef struct {
    uint64_t st_dev;
    uint8_t  __pad0[4];
    uint32_t __st_ino;
    uint32_t st_mode;
    uint32_t st_nlink;
    uint32_t st_uid;
    uint32_t st_gid;
    uint64_t st_rdev;
    uint8_t  __pad3[4];
    int64_t  st_size;
    uint32_t st_blksize;
    uint64_t st_blocks;
    struct { uint32_t tv_sec; uint32_t tv_nsec; } st_atim;
    struct { uint32_t tv_sec; uint32_t tv_nsec; } st_mtim;
    struct { uint32_t tv_sec; uint32_t tv_nsec; } st_ctim;
    uint64_t st_ino;
} stat_bionic;

_Static_assert(sizeof(stat_bionic) == 104, "stat_bionic must be 104 bytes (ARM32 Bionic ABI)");
_Static_assert(offsetof(stat_bionic, st_size) == 48, "stat_bionic.st_size must be at offset 48");
_Static_assert(offsetof(stat_bionic, st_ino) == 96, "stat_bionic.st_ino must be at offset 96");

typedef struct __attribute__((packed)) {
    uint64_t d_ino;
    int64_t  d_off;
    uint16_t d_reclen;
    uint8_t  d_type;
    char     d_name[256];
} dirent_bionic;

/* Initialize OBB virtual filesystem (index ZIP CD, allocate 32x64KB LRU cache) & synthetic /proc.
 * MUST be called before guest ctors and nativeInit! */
int  bionic_io_init(const char *obb_path);
void bionic_io_shutdown(void);
void bionic_io_log_obb_stats(const char *tag);

/* Path remapping: /nevergone/<save> -> ux0:data/nevergone/save/<save>, /proc/<entry> -> synthetic */
void bionic_io_remap_path(const char *in, char *out, size_t out_sz);

/* Direct OBB asset queries for audio_vita / video_vita / AAssetManager */
int     bionic_io_obb_lookup(const char *rel_path, int64_t *out_data_off,
                             uint32_t *out_size, uint16_t *out_method);
ssize_t bionic_io_obb_read_at(int64_t off, void *buf, size_t len);
int     bionic_io_is_virtual_file(FILE *f);

/* Format string helper: rewrites C99 %zu/%zd/%zx -> %lu/%ld/%lx for VitaSDK newlib */
const char *bionic_rewrite_z_fmt(const char *fmt, char *tmp, size_t tmp_sz);

/* Stdio wrappers */
FILE   *bionic_fopen(const char *path, const char *mode);
FILE   *bionic_freopen(const char *path, const char *mode, FILE *stream);
FILE   *bionic_fdopen(int fd, const char *mode);
FILE   *bionic_tmpfile(void);
char   *bionic_tmpnam(char *s);
int     bionic_fclose(FILE *f);
size_t  bionic_fread(void *ptr, size_t size, size_t nmemb, FILE *f);
size_t  bionic_fwrite(const void *ptr, size_t size, size_t nmemb, FILE *f);
int     bionic_fseek(FILE *f, long offset, int whence);
long    bionic_ftell(FILE *f);
int     bionic_fflush(FILE *f);
char   *bionic_fgets(char *s, int size, FILE *f);
int     bionic_fputs(const char *s, FILE *f);
int     bionic_fputc(int c, FILE *f);
int     bionic_putc(int c, FILE *f);
int     bionic_getc(FILE *f);
int     bionic_ungetc(int c, FILE *f);
int     bionic_setvbuf(FILE *f, char *buf, int mode, size_t size);
int     bionic_printf(const char *fmt, ...);
int     bionic_vprintf(const char *fmt, va_list ap);
int     bionic_puts(const char *s);
int     bionic_fprintf(FILE *f, const char *fmt, ...);
int     bionic_vfprintf(FILE *f, const char *fmt, va_list ap);
int     bionic_sprintf(char *buf, const char *fmt, ...);
int     bionic_vsprintf(char *buf, const char *fmt, va_list ap);
int     bionic_snprintf(char *buf, size_t size, const char *fmt, ...);
int     bionic_vsnprintf(char *buf, size_t size, const char *fmt, va_list ap);
int     bionic_fscanf(FILE *f, const char *fmt, ...);
int     bionic_sscanf(const char *str, const char *fmt, ...);
void    bionic_perror(const char *s);
wint_t  bionic_getwc(FILE *f);
wint_t  bionic_putwc(wchar_t wc, FILE *f);
wint_t  bionic_ungetwc(wint_t wc, FILE *f);

/* POSIX fd / filesystem / mmap wrappers */
int            bionic_open(const char *path, int flags, ...);
int            bionic_mkstemp(char *tmpl);
int            bionic_close(int fd);
int            bionic_dup2(int oldfd, int newfd);
ssize_t        bionic_read(int fd, void *buf, size_t count);
ssize_t        bionic_write(int fd, const void *buf, size_t count);
ssize_t        bionic_writev(int fd, const void *iov, int iovcnt);
off_t          bionic_lseek(int fd, off_t offset, int whence);
int64_t        bionic_lseek64(int fd, int64_t offset, int whence);
int            bionic_stat(const char *path, stat_bionic *buf);
int            bionic_lstat(const char *path, stat_bionic *buf);
int            bionic_fstat(int fd, stat_bionic *buf);
int            bionic_access(const char *path, int mode);
int            bionic_chmod(const char *path, mode_t mode);
int            bionic_mkdir(const char *path, mode_t mode);
int            bionic_unlink(const char *path);
int            bionic_rmdir(const char *path);
int            bionic_rename(const char *oldpath, const char *newpath);
DIR           *bionic_opendir(const char *path);
dirent_bionic *bionic_readdir(DIR *dir);
int            bionic_closedir(DIR *dir);
int            bionic_fcntl(int fd, int cmd, ...);
int            bionic_ioctl(int fd, unsigned long req, ...);
int            bionic_isatty(int fd);
void          *bionic_mmap(void *addr, size_t length, int prot, int flags, int fd, off_t offset);
int            bionic_munmap(void *addr, size_t length);

#ifdef __cplusplus
}
#endif

#endif /* NG_BIONIC_IO_H */
