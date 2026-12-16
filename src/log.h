#ifndef DEFENDER_TRAY_LOG_H
#define DEFENDER_TRAY_LOG_H

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

BOOL get_log_path(wchar_t *out, size_t cap);
void log_write(const char *msg);
void log_write_u32(const char *prefix, DWORD val);
void log_write_hex(const char *prefix, DWORD val);

#endif
