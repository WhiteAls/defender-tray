#include "strutil.h"

void wstr_copy(wchar_t *dst, size_t cap, const wchar_t *src) {
    size_t pos = 0;
    wstr_append(dst, cap, &pos, src);
}

BOOL wstr_eq(const wchar_t *a, const wchar_t *b) {
    while (*a && *b) {
        if (*a != *b) {
            return FALSE;
        }
        a++;
        b++;
    }
    return *a == *b;
}

void wstr_append(wchar_t *dst, size_t cap, size_t *pos, const wchar_t *src) {
    while (*src && *pos + 1 < cap) {
        dst[(*pos)++] = *src++;
    }
    if (*pos < cap) {
        dst[*pos] = L'\0';
    }
}

void xml_append_escaped(wchar_t *dst, size_t cap, size_t *pos, const wchar_t *src) {
    while (*src && *pos + 6 < cap) {
        const wchar_t *rep = NULL;
        switch (*src) {
        case L'&':
            rep = L"&amp;";
            break;
        case L'<':
            rep = L"&lt;";
            break;
        case L'>':
            rep = L"&gt;";
            break;
        case L'"':
            rep = L"&quot;";
            break;
        case L'\'':
            rep = L"&apos;";
            break;
        default:
            dst[(*pos)++] = *src;
            break;
        }
        if (rep) {
            wstr_append(dst, cap, pos, rep);
        }
        src++;
    }
    if (*pos < cap) {
        dst[*pos] = L'\0';
    }
}
