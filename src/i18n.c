#define DEFENDER_TRAY_I18N_IMPL
#include "i18n.h"
#include "strutil.h"

static const wchar_t KEY_APP_PREFS[] = L"Software\\DefenderTray";
static const wchar_t VAL_LANG[] = L"Lang";

static size_t g_locale_idx;
static BOOL g_lang_auto;

static size_t detect_system_locale(void) {
    WORD primary = PRIMARYLANGID(GetUserDefaultUILanguage());
    for (size_t i = 0; i < LOCALE_COUNT; i++) {
        if (kLocales[i].lang_id == primary) {
            return i;
        }
    }
    return 0;
}

static void save_lang_pref(const wchar_t *code) {
    HKEY key = NULL;
    LONG rc = RegCreateKeyExW(HKEY_CURRENT_USER, KEY_APP_PREFS, 0, NULL, 0,
                              KEY_SET_VALUE, NULL, &key, NULL);
    if (rc != ERROR_SUCCESS) {
        return;
    }
    DWORD bytes = (DWORD)((lstrlenW(code) + 1) * sizeof(wchar_t));
    RegSetValueExW(key, VAL_LANG, 0, REG_SZ, (const BYTE *)code, bytes);
    RegCloseKey(key);
}

void i18n_init(void) {
    wchar_t saved[16];
    DWORD bytes = sizeof(saved);
    g_lang_auto = TRUE;
    g_locale_idx = detect_system_locale();

    LONG rc = RegGetValueW(HKEY_CURRENT_USER, KEY_APP_PREFS, VAL_LANG, RRF_RT_REG_SZ,
                           NULL, saved, &bytes);
    if (rc != ERROR_SUCCESS || wstr_eq(saved, L"auto")) {
        return;
    }
    for (size_t i = 0; i < LOCALE_COUNT; i++) {
        if (wstr_eq(saved, kStrPool + kLocales[i].code_off)) {
            g_lang_auto = FALSE;
            g_locale_idx = i;
            return;
        }
    }
}

const wchar_t *i18n_str(StrId id) {
    if (id >= STR_COUNT) {
        return L"";
    }
    return kStrPool + kLocales[g_locale_idx].offsets[id];
}

size_t i18n_count(void) {
    return LOCALE_COUNT;
}

const wchar_t *i18n_locale_name(size_t idx) {
    if (idx >= LOCALE_COUNT) {
        return L"";
    }
    return kStrPool + kLocales[idx].name_off;
}

size_t i18n_current_index(void) {
    return g_locale_idx;
}

BOOL i18n_is_auto(void) {
    return g_lang_auto;
}

void i18n_set_auto(void) {
    g_lang_auto = TRUE;
    g_locale_idx = detect_system_locale();
    save_lang_pref(L"auto");
}

void i18n_set_locale(size_t idx) {
    if (idx >= LOCALE_COUNT) {
        return;
    }
    g_lang_auto = FALSE;
    g_locale_idx = idx;
    save_lang_pref(kStrPool + kLocales[idx].code_off);
}
