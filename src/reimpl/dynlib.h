#ifndef NG_DYNLIB_H
#define NG_DYNLIB_H

#include "loader/so_util.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

int       dynlib_resolve_module(const so_module *mod, int default_only);
uintptr_t dynlib_lookup(const char *symbol);

#ifdef __cplusplus
}
#endif

#endif /* NG_DYNLIB_H */
