#include "defender.h"
#include "log.h"

static const wchar_t KEY_POLICY_ROOT[] =
    L"SOFTWARE\\Policies\\Microsoft\\Windows Defender";
static const wchar_t KEY_POLICY_RTP[] =
    L"SOFTWARE\\Policies\\Microsoft\\Windows Defender\\Real-Time Protection";
static const wchar_t KEY_TASK_ENTRY[] =
    L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion"
    L"\\Schedule\\TaskCache\\Tree\\" AUTOSTART_TASK_NAME;

static const wchar_t *const POLICY_VALUES[] = {
    L"DisableRealtimeMonitoring",   L"DisableBehaviorMonitoring",
    L"DisableOnAccessProtection",   L"DisableIOAVProtection",
    L"DisableScanOnRealtimeEnable",
};

DefenderState resolve_defender_state(BOOL service_running, BOOL tamper_protected,
                                     BOOL rt_disabled, BOOL policy_disabled) {
    if (!service_running || rt_disabled) {
        return DEF_STATE_OFF;
    }
    if (tamper_protected) {
        /* Defender ignores policy keys while Tamper Protection is active. */
        return DEF_STATE_TAMPER_LOCKED;
    }
    return policy_disabled ? DEF_STATE_OFF : DEF_STATE_ON;
}

static BOOL read_hklm_dword(const wchar_t *subkey, const wchar_t *value_name,
                            DWORD *out) {
    DWORD size = sizeof(*out);
    LONG rc = RegGetValueW(HKEY_LOCAL_MACHINE, subkey, value_name,
                           RRF_RT_REG_DWORD | RRF_SUBKEY_WOW6464KEY, NULL, out, &size);
    return rc == ERROR_SUCCESS;
}

static BOOL is_windefend_running(void) {
    SC_HANDLE scm = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT);
    if (!scm) {
        return TRUE;
    }
    SC_HANDLE svc = OpenServiceW(scm, L"WinDefend", SERVICE_QUERY_STATUS);
    if (!svc) {
        CloseServiceHandle(scm);
        return FALSE;
    }
    SERVICE_STATUS st;
    ZeroMemory(&st, sizeof(st));
    BOOL running = QueryServiceStatus(svc, &st) && st.dwCurrentState == SERVICE_RUNNING;
    CloseServiceHandle(svc);
    CloseServiceHandle(scm);
    return running;
}

BOOL is_process_elevated(void) {
    HANDLE token = NULL;
    TOKEN_ELEVATION elev;
    DWORD len = sizeof(elev);
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
        return FALSE;
    }
    ZeroMemory(&elev, sizeof(elev));
    BOOL ok = GetTokenInformation(token, TokenElevation, &elev, sizeof(elev), &len);
    CloseHandle(token);
    return ok && elev.TokenIsElevated != 0;
}

BOOL is_tamper_protected(void) {
    DWORD val = 0;
    /* Bit 0 of TamperProtection is 1 when enabled (5=on, 4 or 0=off). */
    return read_hklm_dword(KEY_DEF_FEATURES, L"TamperProtection", &val) &&
           (val & 1u) != 0;
}

void query_defender_status(DefenderStatus *out) {
    DWORD val = 0;
    BOOL rt_disabled = FALSE;
    ZeroMemory(out, sizeof(*out));
    out->service_running = is_windefend_running();
    out->tamper_protected = is_tamper_protected();

    if (read_hklm_dword(KEY_DEF_RTP, L"DisableRealtimeMonitoring", &val)) {
        rt_disabled = (val == 1u);
    }
    if (read_hklm_dword(KEY_POLICY_RTP, L"DisableRealtimeMonitoring", &val)) {
        out->policy_disabled = (val == 1u);
    }
    out->state = resolve_defender_state(out->service_running, out->tamper_protected,
                                        rt_disabled, out->policy_disabled);
}

BOOL is_autostart_installed(void) {
    HKEY key = NULL;
    LONG rc = RegOpenKeyExW(HKEY_LOCAL_MACHINE, KEY_TASK_ENTRY, 0,
                            KEY_QUERY_VALUE | KEY_WOW64_64KEY, &key);
    if (rc == ERROR_SUCCESS) {
        RegCloseKey(key);
        return TRUE;
    }
    return FALSE;
}

BOOL write_policy_keys(BOOL disable) {
    HKEY key = NULL;
    LONG rc = 0;
    size_t count = sizeof(POLICY_VALUES) / sizeof(POLICY_VALUES[0]);

    if (disable) {
        DWORD one = 1;
        rc = RegCreateKeyExW(HKEY_LOCAL_MACHINE, KEY_POLICY_RTP, 0, NULL, 0,
                             KEY_SET_VALUE | KEY_WOW64_64KEY, NULL, &key, NULL);
        if (rc != ERROR_SUCCESS) {
            log_write_u32("policy create failed err=", (DWORD)rc);
            return FALSE;
        }
        for (size_t i = 0; i < count; i++) {
            rc = RegSetValueExW(key, POLICY_VALUES[i], 0, REG_DWORD, (const BYTE *)&one,
                                sizeof(one));
            if (rc != ERROR_SUCCESS) {
                log_write_u32("policy set failed err=", (DWORD)rc);
                RegCloseKey(key);
                return FALSE;
            }
        }
        RegCloseKey(key);
        log_write("policy disable keys written");
        return TRUE;
    }

    rc = RegOpenKeyExW(HKEY_LOCAL_MACHINE, KEY_POLICY_RTP, 0,
                       KEY_SET_VALUE | KEY_WOW64_64KEY, &key);
    if (rc == ERROR_FILE_NOT_FOUND) {
        log_write("policy keys already absent");
        return TRUE;
    }
    if (rc != ERROR_SUCCESS) {
        log_write_u32("policy open failed err=", (DWORD)rc);
        return FALSE;
    }
    for (size_t i = 0; i < count; i++) {
        LONG del_rc = RegDeleteValueW(key, POLICY_VALUES[i]);
        if (del_rc != ERROR_SUCCESS && del_rc != ERROR_FILE_NOT_FOUND) {
            log_write_u32("policy delete failed err=", (DWORD)del_rc);
            RegCloseKey(key);
            return FALSE;
        }
    }
    RegCloseKey(key);
    RegDeleteKeyExW(HKEY_LOCAL_MACHINE, KEY_POLICY_RTP, KEY_WOW64_64KEY, 0);
    RegDeleteKeyExW(HKEY_LOCAL_MACHINE, KEY_POLICY_ROOT, KEY_WOW64_64KEY, 0);
    log_write("policy disable keys removed");
    return TRUE;
}

DWORD wait_process(HANDLE h_proc, DWORD timeout_ms, DWORD fallback_rc,
                   const char *tag) {
    DWORD code = fallback_rc;
    if (WaitForSingleObject(h_proc, timeout_ms) == WAIT_TIMEOUT) {
        log_write(tag);
        TerminateProcess(h_proc, fallback_rc);
    } else {
        GetExitCodeProcess(h_proc, &code);
    }
    return code;
}
