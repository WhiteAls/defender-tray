#include "log.h"
#include "strutil.h"

#define LOG_MAX_BYTES 65536u

static wchar_t g_log_path[MAX_PATH];

static const wchar_t *resolve_log_path(void) {
    if (g_log_path[0] != L'\0') {
        return g_log_path;
    }
    wchar_t base[MAX_PATH];
    DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", base, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) {
        n = GetTempPathW(MAX_PATH, base);
        if (n == 0 || n >= MAX_PATH) {
            return NULL;
        }
    }
    size_t pos = 0;
    wstr_append(g_log_path, MAX_PATH, &pos, base);
    if (pos > 0 && g_log_path[pos - 1] != L'\\') {
        wstr_append(g_log_path, MAX_PATH, &pos, L"\\");
    }
    wstr_append(g_log_path, MAX_PATH, &pos, L"DefenderTray");
    CreateDirectoryW(g_log_path, NULL);
    wstr_append(g_log_path, MAX_PATH, &pos, L"\\defender-tray.log");
    return g_log_path;
}

BOOL get_log_path(wchar_t *out, size_t cap) {
    const wchar_t *path = resolve_log_path();
    if (!path) {
        return FALSE;
    }
    wstr_copy(out, cap, path);
    return TRUE;
}

static void rotate_log(const wchar_t *path) {
    wchar_t old_path[MAX_PATH + 8];
    size_t p = 0;
    wstr_append(old_path, MAX_PATH + 8, &p, path);
    wstr_append(old_path, MAX_PATH + 8, &p, L".old");
    MoveFileExW(path, old_path, MOVEFILE_REPLACE_EXISTING);
}

void log_write(const char *msg) {
    const wchar_t *path = resolve_log_path();
    if (!path) {
        return;
    }

    HANDLE hf = CreateFileW(path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE,
                            NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hf == INVALID_HANDLE_VALUE) {
        return;
    }

    LARGE_INTEGER sz;
    if (GetFileSizeEx(hf, &sz) && sz.QuadPart >= LOG_MAX_BYTES) {
        CloseHandle(hf);
        rotate_log(path);
        hf = CreateFileW(path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE,
                         NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (hf == INVALID_HANDLE_VALUE) {
            return;
        }
    }

    SYSTEMTIME st;
    GetLocalTime(&st);
    char line[1024];
    int len = wsprintfA(line, "[%04u-%02u-%02u %02u:%02u:%02u] %.240s\r\n", st.wYear,
                        st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, msg);
    if (len > 0) {
        DWORD written = 0;
        WriteFile(hf, line, (DWORD)len, &written, NULL);
    }
    CloseHandle(hf);
}

void log_write_u32(const char *prefix, DWORD val) {
    char buf[256];
    wsprintfA(buf, "%.220s%lu", prefix, (unsigned long)val);
    log_write(buf);
}

void log_write_hex(const char *prefix, DWORD val) {
    char buf[256];
    wsprintfA(buf, "%.220s0x%08lX", prefix, (unsigned long)val);
    log_write(buf);
}
