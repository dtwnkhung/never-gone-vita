#include "reimpl/bionic_errno.h"
#include "reimpl/logger.h"

#include <errno.h>
#include <string.h>
#include <psp2/kernel/clib.h>

/* --------------------------------------------------------------------------
 * Bionic ARM32 ctype, tolower, toupper tables (257 entries, index -1..255)
 * Explicit Bionic flag bits (independent of newlib <ctype.h>).
 * -------------------------------------------------------------------------- */
#define B_U 0x01
#define B_L 0x02
#define B_N 0x04
#define B_S 0x08
#define B_P 0x10
#define B_C 0x20
#define B_X 0x40
#define B_B 0x80

static const char g_bionic_ctype_tab[257] = {
    0,
    B_C,     B_C,     B_C,     B_C,     B_C,     B_C,     B_C,     B_C,
    B_C,     B_C|B_S, B_C|B_S, B_C|B_S, B_C|B_S, B_C|B_S, B_C,     B_C,
    B_C,     B_C,     B_C,     B_C,     B_C,     B_C,     B_C,     B_C,
    B_C,     B_C,     B_C,     B_C,     B_C,     B_C,     B_C,     B_C,
    B_S|B_B, B_P,     B_P,     B_P,     B_P,     B_P,     B_P,     B_P,
    B_P,     B_P,     B_P,     B_P,     B_P,     B_P,     B_P,     B_P,
    B_N,     B_N,     B_N,     B_N,     B_N,     B_N,     B_N,     B_N,
    B_N,     B_N,     B_P,     B_P,     B_P,     B_P,     B_P,     B_P,
    B_P,     B_U|B_X, B_U|B_X, B_U|B_X, B_U|B_X, B_U|B_X, B_U|B_X, B_U,
    B_U,     B_U,     B_U,     B_U,     B_U,     B_U,     B_U,     B_U,
    B_U,     B_U,     B_U,     B_U,     B_U,     B_U,     B_U,     B_U,
    B_U,     B_U,     B_U,     B_P,     B_P,     B_P,     B_P,     B_P,
    B_P,     B_L|B_X, B_L|B_X, B_L|B_X, B_L|B_X, B_L|B_X, B_L|B_X, B_L,
    B_L,     B_L,     B_L,     B_L,     B_L,     B_L,     B_L,     B_L,
    B_L,     B_L,     B_L,     B_L,     B_L,     B_L,     B_L,     B_L,
    B_L,     B_L,     B_L,     B_P,     B_P,     B_P,     B_P,     B_C
};

static const short g_bionic_tolower_tab[257] = {
    EOF,
    0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f,
    0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1a, 0x1b, 0x1c, 0x1d, 0x1e, 0x1f,
    0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27, 0x28, 0x29, 0x2a, 0x2b, 0x2c, 0x2d, 0x2e, 0x2f,
    0x30, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3a, 0x3b, 0x3c, 0x3d, 0x3e, 0x3f,
    0x40, 'a',  'b',  'c',  'd',  'e',  'f',  'g',  'h',  'i',  'j',  'k',  'l',  'm',  'n',  'o',
    'p',  'q',  'r',  's',  't',  'u',  'v',  'w',  'x',  'y',  'z',  0x5b, 0x5c, 0x5d, 0x5e, 0x5f,
    0x60, 0x61, 0x62, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6a, 0x6b, 0x6c, 0x6d, 0x6e, 0x6f,
    0x70, 0x71, 0x72, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7a, 0x7b, 0x7c, 0x7d, 0x7e, 0x7f,
    0x80, 0x81, 0x82, 0x83, 0x84, 0x85, 0x86, 0x87, 0x88, 0x89, 0x8a, 0x8b, 0x8c, 0x8d, 0x8e, 0x8f,
    0x90, 0x91, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9a, 0x9b, 0x9c, 0x9d, 0x9e, 0x9f,
    0xa0, 0xa1, 0xa2, 0xa3, 0xa4, 0xa5, 0xa6, 0xa7, 0xa8, 0xa9, 0xaa, 0xab, 0xac, 0xad, 0xae, 0xaf,
    0xb0, 0xb1, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6, 0xb7, 0xb8, 0xb9, 0xba, 0xbb, 0xbc, 0xbd, 0xbe, 0xbf,
    0xc0, 0xc1, 0xc2, 0xc3, 0xc4, 0xc5, 0xc6, 0xc7, 0xc8, 0xc9, 0xca, 0xcb, 0xcc, 0xcd, 0xce, 0xcf,
    0xd0, 0xd1, 0xd2, 0xd3, 0xd4, 0xd5, 0xd6, 0xd7, 0xd8, 0xd9, 0xda, 0xdb, 0xdc, 0xdd, 0xde, 0xdf,
    0xe0, 0xe1, 0xe2, 0xe3, 0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9, 0xea, 0xeb, 0xec, 0xed, 0xee, 0xef,
    0xf0, 0xf1, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8, 0xf9, 0xfa, 0xfb, 0xfc, 0xfd, 0xfe, 0xff
};

static const short g_bionic_toupper_tab[257] = {
    EOF,
    0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f,
    0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1a, 0x1b, 0x1c, 0x1d, 0x1e, 0x1f,
    0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27, 0x28, 0x29, 0x2a, 0x2b, 0x2c, 0x2d, 0x2e, 0x2f,
    0x30, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3a, 0x3b, 0x3c, 0x3d, 0x3e, 0x3f,
    0x40, 0x41, 0x42, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49, 0x4a, 0x4b, 0x4c, 0x4d, 0x4e, 0x4f,
    0x50, 0x51, 0x52, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5a, 0x5b, 0x5c, 0x5d, 0x5e, 0x5f,
    0x60, 'A',  'B',  'C',  'D',  'E',  'F',  'G',  'H',  'I',  'J',  'K',  'L',  'M',  'N',  'O',
    'P',  'Q',  'R',  'S',  'T',  'U',  'V',  'W',  'X',  'Y',  'Z',  0x7b, 0x7c, 0x7d, 0x7e, 0x7f,
    0x80, 0x81, 0x82, 0x83, 0x84, 0x85, 0x86, 0x87, 0x88, 0x89, 0x8a, 0x8b, 0x8c, 0x8d, 0x8e, 0x8f,
    0x90, 0x91, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9a, 0x9b, 0x9c, 0x9d, 0x9e, 0x9f,
    0xa0, 0xa1, 0xa2, 0xa3, 0xa4, 0xa5, 0xa6, 0xa7, 0xa8, 0xa9, 0xaa, 0xab, 0xac, 0xad, 0xae, 0xaf,
    0xb0, 0xb1, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6, 0xb7, 0xb8, 0xb9, 0xba, 0xbb, 0xbc, 0xbd, 0xbe, 0xbf,
    0xc0, 0xc1, 0xc2, 0xc3, 0xc4, 0xc5, 0xc6, 0xc7, 0xc8, 0xc9, 0xca, 0xcb, 0xcc, 0xcd, 0xce, 0xcf,
    0xd0, 0xd1, 0xd2, 0xd3, 0xd4, 0xd5, 0xd6, 0xd7, 0xd8, 0xd9, 0xda, 0xdb, 0xdc, 0xdd, 0xde, 0xdf,
    0xe0, 0xe1, 0xe2, 0xe3, 0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9, 0xea, 0xeb, 0xec, 0xed, 0xee, 0xef,
    0xf0, 0xf1, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8, 0xf9, 0xfa, 0xfb, 0xfc, 0xfd, 0xfe, 0xff
};

const char  *_bionic_ctype_       = &g_bionic_ctype_tab[0];
const short *_bionic_tolower_tab_ = &g_bionic_tolower_tab[0];
const short *_bionic_toupper_tab_ = &g_bionic_toupper_tab[0];

bionic_file_t _bionic_sF[3];

int bionic_stdstream_kind(const FILE *f) {
    if (!f) return 0;
    if ((const void *)f == (const void *)&_bionic_sF[0] || f == stdin)  return 1;
    if ((const void *)f == (const void *)&_bionic_sF[1] || f == stdout) return 2;
    if ((const void *)f == (const void *)&_bionic_sF[2] || f == stderr) return 3;
    return 0;
}

typedef struct {
    int         newlib_val;
    int         bionic_val;
    const char *desc;
} errno_map_entry;

static const errno_map_entry k_errno_map[] = {
    { 0,               0,   "Success" },
    { EPERM,           1,   "Operation not permitted" },
    { ENOENT,          2,   "No such file or directory" },
    { ESRCH,           3,   "No such process" },
    { EINTR,           4,   "Interrupted system call" },
    { EIO,             5,   "I/O error" },
    { ENXIO,           6,   "No such device or address" },
    { E2BIG,           7,   "Argument list too long" },
    { ENOEXEC,         8,   "Exec format error" },
    { EBADF,           9,   "Bad file descriptor" },
    { ECHILD,          10,  "No child processes" },
    { EAGAIN,          11,  "Try again" },
    { ENOMEM,          12,  "Out of memory" },
    { EACCES,          13,  "Permission denied" },
    { EFAULT,          14,  "Bad address" },
    { ENOTBLK,         15,  "Block device required" },
    { EBUSY,           16,  "Device or resource busy" },
    { EEXIST,          17,  "File exists" },
    { EXDEV,           18,  "Cross-device link" },
    { ENODEV,          19,  "No such device" },
    { ENOTDIR,         20,  "Not a directory" },
    { EISDIR,          21,  "Is a directory" },
    { EINVAL,          22,  "Invalid argument" },
    { ENFILE,          23,  "File table overflow" },
    { EMFILE,          24,  "Too many open files" },
    { ENOTTY,          25,  "Inappropriate ioctl for device" },
    { ETXTBSY,         26,  "Text file busy" },
    { EFBIG,           27,  "File too large" },
    { ENOSPC,          28,  "No space left on device" },
    { ESPIPE,          29,  "Illegal seek" },
    { EROFS,           30,  "Read-only file system" },
    { EMLINK,          31,  "Too many links" },
    { EPIPE,           32,  "Broken pipe" },
    { EDOM,            33,  "Math argument out of domain of func" },
    { ERANGE,          34,  "Math result not representable" },
    { EDEADLK,         35,  "Resource deadlock would occur" },
    { ENAMETOOLONG,    36,  "File name too long" },
    { ENOLCK,          37,  "No record locks available" },
    { ENOSYS,          38,  "Function not implemented" },
    { ENOTEMPTY,       39,  "Directory not empty" },
    { ELOOP,           40,  "Too many symbolic links encountered" },
    { ENOMSG,          42,  "No message of desired type" },
    { EIDRM,           43,  "Identifier removed" },
    { ENOSTR,          60,  "Device not a stream" },
    { ENODATA,         61,  "No data available" },
    { ETIME,           62,  "Timer expired" },
    { ENOSR,           63,  "Out of streams resources" },
    { EREMOTE,         66,  "Object is remote" },
    { ENOLINK,         67,  "Link has been severed" },
    { EPROTO,          71,  "Protocol error" },
    { EMULTIHOP,       72,  "Multihop attempted" },
    { EBADMSG,         74,  "Not a data message" },
    { EOVERFLOW,       75,  "Value too large for defined data type" },
    { EILSEQ,          84,  "Illegal byte sequence" },
    { EUSERS,          87,  "Too many users" },
    { ENOTSOCK,        88,  "Socket operation on non-socket" },
    { EDESTADDRREQ,    89,  "Destination address required" },
    { EMSGSIZE,        90,  "Message too long" },
    { EPROTOTYPE,      91,  "Protocol wrong type for socket" },
    { ENOPROTOOPT,     92,  "Protocol not available" },
    { EPROTONOSUPPORT, 93,  "Protocol not supported" },
    { ESOCKTNOSUPPORT, 94,  "Socket type not supported" },
    { EOPNOTSUPP,      95,  "Operation not supported on transport endpoint" },
    { EPFNOSUPPORT,    96,  "Protocol family not supported" },
    { EAFNOSUPPORT,    97,  "Address family not supported by protocol" },
    { EADDRINUSE,      98,  "Address already in use" },
    { EADDRNOTAVAIL,   99,  "Cannot assign requested address" },
    { ENETDOWN,        100, "Network is down" },
    { ENETUNREACH,     101, "Network is unreachable" },
    { ENETRESET,       102, "Network dropped connection because of reset" },
    { ECONNABORTED,    103, "Software caused connection abort" },
    { ECONNRESET,      104, "Connection reset by peer" },
    { ENOBUFS,         105, "No buffer space available" },
    { EISCONN,         106, "Transport endpoint is already connected" },
    { ENOTCONN,        107, "Transport endpoint is not connected" },
    { ESHUTDOWN,       108, "Cannot send after transport endpoint shutdown" },
    { ETOOMANYREFS,    109, "Too many references: cannot splice" },
    { ETIMEDOUT,       110, "Connection timed out" },
    { ECONNREFUSED,    111, "Connection refused" },
    { EHOSTDOWN,       112, "Host is down" },
    { EHOSTUNREACH,    113, "No route to host" },
    { EALREADY,        114, "Operation already in progress" },
    { EINPROGRESS,     115, "Operation now in progress" },
    { ESTALE,          116, "Stale NFS file handle" },
    { EDQUOT,          122, "Quota exceeded" },
    { ECANCELED,       125, "Operation canceled" },
    { EOWNERDEAD,      130, "Owner died" },
    { ENOTRECOVERABLE, 131, "State not recoverable" },
};

int bionic_errno_from_newlib(int newlib_err) {
    for (size_t i = 0; i < sizeof(k_errno_map) / sizeof(k_errno_map[0]); i++) {
        if (k_errno_map[i].newlib_val == newlib_err) {
            return k_errno_map[i].bionic_val;
        }
    }
    return newlib_err;
}

int bionic_errno_to_newlib(int bionic_err) {
    for (size_t i = 0; i < sizeof(k_errno_map) / sizeof(k_errno_map[0]); i++) {
        if (k_errno_map[i].bionic_val == bionic_err) {
            return k_errno_map[i].newlib_val;
        }
    }
    return bionic_err;
}

typedef struct {
    int inited;
    int bionic_val;
    int last_bionic;
    int last_newlib;
} bionic_errno_tls_t;

static __thread bionic_errno_tls_t g_errno_tls;

void bionic_errno_set_from_newlib(int newlib_err) {
    errno = newlib_err;
    g_errno_tls.inited = 1;
    g_errno_tls.bionic_val = bionic_errno_from_newlib(newlib_err);
    g_errno_tls.last_bionic = g_errno_tls.bionic_val;
    g_errno_tls.last_newlib = newlib_err;
}

void bionic_errno_set_bionic(int bionic_err) {
    int n = bionic_errno_to_newlib(bionic_err);
    errno = n;
    g_errno_tls.inited = 1;
    g_errno_tls.bionic_val = bionic_err;
    g_errno_tls.last_bionic = bionic_err;
    g_errno_tls.last_newlib = n;
}

int *bionic_errno(void) {
    int cur_newlib = errno;
    if (!g_errno_tls.inited) {
        g_errno_tls.inited = 1;
        g_errno_tls.bionic_val = bionic_errno_from_newlib(cur_newlib);
        g_errno_tls.last_bionic = g_errno_tls.bionic_val;
        g_errno_tls.last_newlib = cur_newlib;
        return &g_errno_tls.bionic_val;
    }

    int native_changed = (cur_newlib != g_errno_tls.last_newlib);
    int guest_changed = (g_errno_tls.bionic_val != g_errno_tls.last_bionic);
    if (native_changed) {
        g_errno_tls.bionic_val = bionic_errno_from_newlib(cur_newlib);
    } else if (guest_changed) {
        errno = bionic_errno_to_newlib(g_errno_tls.bionic_val);
        cur_newlib = errno;
    }

    g_errno_tls.last_newlib = cur_newlib;
    g_errno_tls.last_bionic = g_errno_tls.bionic_val;
    return &g_errno_tls.bionic_val;
}

char *bionic_strerror(int errnum) {
    for (size_t i = 0; i < sizeof(k_errno_map) / sizeof(k_errno_map[0]); i++) {
        if (k_errno_map[i].bionic_val == errnum) {
            return (char *)k_errno_map[i].desc;
        }
    }
    return (char *)"Unknown error";
}

int bionic_strerror_r(int errnum, char *buf, size_t buflen) {
    if (!buf || buflen == 0) return 22; /* EINVAL */
    const char *msg = bionic_strerror(errnum);
    size_t len = strlen(msg);
    if (len >= buflen) {
        memcpy(buf, msg, buflen - 1);
        buf[buflen - 1] = '\0';
        return 34; /* ERANGE */
    }
    memcpy(buf, msg, len + 1);
    return 0;
}

void bionic_assert2(const char *file, int line, const char *func, const char *expr) {
    LOGE("FATAL __assert2: %s:%d (%s): %s",
         file ? file : "(null)", line,
         func ? func : "(null)", expr ? expr : "(null)");
    ng_log_flush();
    sceClibAbort();
}
