#ifndef NG_LOGGER_H
#define NG_LOGGER_H

#include <stdarg.h>

#ifdef __cplusplus
extern "C" {
#endif

void ng_log_init(const char *path);
void ng_log_flush(void);
void ng_log_close(void);
void ng_log_vprintf(const char *tag, const char *fmt, va_list ap);
void ng_log_printf(const char *tag, const char *fmt, ...);

#define LOGI(fmt, ...) ng_log_printf("INFO", fmt, ##__VA_ARGS__)
#define LOGW(fmt, ...) ng_log_printf("WARN", fmt, ##__VA_ARGS__)
#define LOGE(fmt, ...) ng_log_printf("ERR ", fmt, ##__VA_ARGS__)
#define LOGD(fmt, ...) ng_log_printf("DBG ", fmt, ##__VA_ARGS__)

#ifdef __cplusplus
}
#endif

#endif /* NG_LOGGER_H */
