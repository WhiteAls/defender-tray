#ifndef DEFENDER_TRAY_STRUTIL_H
#define DEFENDER_TRAY_STRUTIL_H

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

void wstr_copy(wchar_t *dst, size_t cap, const wchar_t *src);
BOOL wstr_eq(const wchar_t *a, const wchar_t *b);
void wstr_append(wchar_t *dst, size_t cap, size_t *pos, const wchar_t *src);
void xml_append_escaped(wchar_t *dst, size_t cap, size_t *pos, const wchar_t *src);

#endif
