#ifndef NG_BIONIC_ERRNO_H
#define NG_BIONIC_ERRNO_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Android ARM32 Bionic struct __sFILE is 84 bytes (0x54).
 * Guest code computes stdin=&__sF[0] (+0), stdout=&__sF[1] (+84), stderr=&__sF[2] (+168). */
typedef struct {
    uint8_t raw[84];
} bionic_file_t;

_Static_assert(sizeof(bionic_file_t) == 84, "Bionic ARM32 FILE must be 84 bytes");

/* Bionic double-indirection pointer globals (R_ARM_GLOB_DAT):
 *   _ctype_       -> const char*  (257-byte table, indexed [c + 1], verified ldrb @ 0x4b19e8)
 *   _tolower_tab_ -> const short* (257-short table, indexed [c + 1], verified ldrsh @ 0x49e65e)
 *   _toupper_tab_ -> const short* (257-short table, indexed [c + 1]) */
extern const char  *_bionic_ctype_;
extern const short *_bionic_tolower_tab_;
extern const short *_bionic_toupper_tab_;

extern bionic_file_t _bionic_sF[3];

/* Returns 1=stdin, 2=stdout, 3=stderr, 0=normal FILE* */
int bionic_stdstream_kind(const FILE *f);

int  bionic_errno_from_newlib(int newlib_err);
int  bionic_errno_to_newlib(int bionic_err);
void bionic_errno_set_from_newlib(int newlib_err);
void bionic_errno_set_bionic(int bionic_err);

int  *bionic_errno(void);
char *bionic_strerror(int errnum);
int   bionic_strerror_r(int errnum, char *buf, size_t buflen);

void bionic_assert2(const char *file, int line, const char *func, const char *expr);

#ifdef __cplusplus
}
#endif

#endif /* NG_BIONIC_ERRNO_H */
