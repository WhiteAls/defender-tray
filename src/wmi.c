#define COBJMACROS
#define CINTERFACE
#define WIN32_LEAN_AND_MEAN

#include "defender.h"
#include "log.h"
#include <wbemcli.h>

static const wchar_t *const WMI_PREF_PARAMS[] = {
    L"DisableRealtimeMonitoring",
    L"DisableBehaviorMonitoring",
    L"DisableIOAVProtection",
    L"DisableScriptScanning",
};

static const GUID kClsidWbemLocator = {
    0x4590f811, 0x1d3a, 0x11d0, {0x89, 0x1f, 0x00, 0xaa, 0x00, 0x4b, 0x2e, 0x24}};
static const GUID kIidWbemLocator = {
    0xdc12a687, 0x737f, 0x11cf, {0x88, 0x4d, 0x00, 0xaa, 0x00, 0x4b, 0x2e, 0x24}};

typedef HRESULT(WINAPI *PfnCoInitializeEx)(LPVOID, DWORD);
typedef HRESULT(WINAPI *PfnCoInitializeSecurity)(PSECURITY_DESCRIPTOR, LONG,
                                                 SOLE_AUTHENTICATION_SERVICE *, void *,
                                                 DWORD, DWORD, void *, DWORD, void *);
typedef HRESULT(WINAPI *PfnCoCreateInstance)(REFCLSID, LPUNKNOWN, DWORD, REFIID,
                                             LPVOID *);
typedef HRESULT(WINAPI *PfnCoSetProxyBlanket)(IUnknown *, DWORD, DWORD, OLECHAR *,
                                              DWORD, DWORD, RPC_AUTH_IDENTITY_HANDLE,
                                              DWORD);
typedef void(WINAPI *PfnCoUninitialize)(void);
typedef BSTR(WINAPI *PfnSysAllocString)(const OLECHAR *);
typedef void(WINAPI *PfnSysFreeString)(BSTR);
typedef HRESULT(WINAPI *PfnVariantClear)(VARIANTARG *);

typedef struct WmiApi {
    HMODULE ole32;
    HMODULE oleaut;
    PfnCoInitializeEx co_init;
    PfnCoInitializeSecurity co_init_sec;
    PfnCoCreateInstance co_create;
    PfnCoSetProxyBlanket co_blanket;
    PfnCoUninitialize co_uninit;
    PfnSysAllocString sys_alloc;
    PfnSysFreeString sys_free;
    PfnVariantClear var_clear;
} WmiApi;

static BOOL wmi_load_api(WmiApi *api) {
    ZeroMemory(api, sizeof(*api));
    api->ole32 = LoadLibraryW(L"ole32.dll");
    api->oleaut = LoadLibraryW(L"oleaut32.dll");
    if (!api->ole32 || !api->oleaut) {
        log_write("wmi load ole32/oleaut32 failed");
        return FALSE;
    }
    api->co_init = (PfnCoInitializeEx)GetProcAddress(api->ole32, "CoInitializeEx");
    api->co_init_sec =
        (PfnCoInitializeSecurity)GetProcAddress(api->ole32, "CoInitializeSecurity");
    api->co_create =
        (PfnCoCreateInstance)GetProcAddress(api->ole32, "CoCreateInstance");
    api->co_blanket =
        (PfnCoSetProxyBlanket)GetProcAddress(api->ole32, "CoSetProxyBlanket");
    api->co_uninit = (PfnCoUninitialize)GetProcAddress(api->ole32, "CoUninitialize");
    api->sys_alloc = (PfnSysAllocString)GetProcAddress(api->oleaut, "SysAllocString");
    api->sys_free = (PfnSysFreeString)GetProcAddress(api->oleaut, "SysFreeString");
    api->var_clear = (PfnVariantClear)GetProcAddress(api->oleaut, "VariantClear");
    if (!api->co_init || !api->co_init_sec || !api->co_create || !api->co_blanket ||
        !api->co_uninit || !api->sys_alloc || !api->sys_free || !api->var_clear) {
        log_write("wmi resolve exports failed");
        return FALSE;
    }
    return TRUE;
}

static void wmi_unload_api(WmiApi *api, BOOL com_init) {
    if (com_init && api->co_uninit) {
        api->co_uninit();
    }
    if (api->oleaut) {
        FreeLibrary(api->oleaut);
    }
    if (api->ole32) {
        FreeLibrary(api->ole32);
    }
}

static IWbemServices *wmi_connect(const WmiApi *api, BOOL *com_init) {
    HRESULT hr = api->co_init(NULL, COINIT_MULTITHREADED);
    if (FAILED(hr)) {
        log_write_hex("wmi CoInitializeEx failed hr=", (DWORD)hr);
        return NULL;
    }
    *com_init = TRUE;

    hr = api->co_init_sec(NULL, -1, NULL, NULL, RPC_C_AUTHN_LEVEL_DEFAULT,
                          RPC_C_IMP_LEVEL_IMPERSONATE, NULL, EOAC_NONE, NULL);
    if (FAILED(hr) && hr != RPC_E_TOO_LATE) {
        log_write_hex("wmi CoInitializeSecurity failed hr=", (DWORD)hr);
        return NULL;
    }

    IWbemLocator *loc = NULL;
    hr = api->co_create(&kClsidWbemLocator, NULL, CLSCTX_INPROC_SERVER,
                        &kIidWbemLocator, (LPVOID *)&loc);
    if (FAILED(hr) || !loc) {
        log_write_hex("wmi CoCreateInstance failed hr=", (DWORD)hr);
        return NULL;
    }

    BSTR ns = api->sys_alloc(L"ROOT\\Microsoft\\Windows\\Defender");
    IWbemServices *svc = NULL;
    if (ns) {
        hr = IWbemLocator_ConnectServer(loc, ns, NULL, NULL, NULL, 0, NULL, NULL, &svc);
        api->sys_free(ns);
    }
    IWbemLocator_Release(loc);
    if (FAILED(hr) || !svc) {
        log_write_hex("wmi ConnectServer failed hr=", (DWORD)hr);
        return NULL;
    }

    hr = api->co_blanket((IUnknown *)svc, RPC_C_AUTHN_WINNT, RPC_C_AUTHZ_NONE, NULL,
                         RPC_C_AUTHN_LEVEL_CALL, RPC_C_IMP_LEVEL_IMPERSONATE, NULL,
                         EOAC_NONE);
    if (FAILED(hr)) {
        log_write_hex("wmi CoSetProxyBlanket failed hr=", (DWORD)hr);
        IWbemServices_Release(svc);
        return NULL;
    }
    return svc;
}

static BOOL wmi_exec_set(const WmiApi *api, IWbemServices *svc, BOOL disable) {
    BSTR cls_name = api->sys_alloc(L"MSFT_MpPreference");
    BSTR meth_name = api->sys_alloc(L"Set");
    IWbemClassObject *cls = NULL;
    IWbemClassObject *in_def = NULL;
    IWbemClassObject *in_inst = NULL;
    IWbemClassObject *out_inst = NULL;
    BOOL ok = FALSE;

    if (!cls_name || !meth_name) {
        goto done;
    }
    HRESULT hr = IWbemServices_GetObject(svc, cls_name, 0, NULL, &cls, NULL);
    if (FAILED(hr) || !cls) {
        log_write_hex("wmi GetObject failed hr=", (DWORD)hr);
        goto done;
    }
    hr = IWbemClassObject_GetMethod(cls, meth_name, 0, &in_def, NULL);
    if (FAILED(hr) || !in_def) {
        log_write_hex("wmi GetMethod failed hr=", (DWORD)hr);
        goto done;
    }
    hr = IWbemClassObject_SpawnInstance(in_def, 0, &in_inst);
    if (FAILED(hr) || !in_inst) {
        log_write_hex("wmi SpawnInstance failed hr=", (DWORD)hr);
        goto done;
    }

    VARIANT v;
    ZeroMemory(&v, sizeof(v));
    v.vt = VT_BOOL;
    v.boolVal = disable ? VARIANT_TRUE : VARIANT_FALSE;
    size_t count = sizeof(WMI_PREF_PARAMS) / sizeof(WMI_PREF_PARAMS[0]);
    for (size_t i = 0; i < count; i++) {
        hr = IWbemClassObject_Put(in_inst, WMI_PREF_PARAMS[i], 0, &v, 0);
        if (FAILED(hr)) {
            log_write_hex("wmi Put failed hr=", (DWORD)hr);
            goto done;
        }
    }

    hr = IWbemServices_ExecMethod(svc, cls_name, meth_name, 0, NULL, in_inst, &out_inst,
                                  NULL);
    if (FAILED(hr)) {
        log_write_hex("wmi ExecMethod failed hr=", (DWORD)hr);
        goto done;
    }
    if (out_inst) {
        VARIANT v_ret;
        ZeroMemory(&v_ret, sizeof(v_ret));
        if (SUCCEEDED(IWbemClassObject_Get(out_inst, L"ReturnValue", 0, &v_ret, NULL,
                                           NULL))) {
            if (v_ret.vt == VT_I4 && v_ret.lVal != 0) {
                log_write_hex("wmi Set ReturnValue=", (DWORD)v_ret.lVal);
            }
            api->var_clear(&v_ret);
        }
    }
    ok = TRUE;

done:
    if (out_inst) {
        IWbemClassObject_Release(out_inst);
    }
    if (in_inst) {
        IWbemClassObject_Release(in_inst);
    }
    if (in_def) {
        IWbemClassObject_Release(in_def);
    }
    if (cls) {
        IWbemClassObject_Release(cls);
    }
    api->sys_free(meth_name);
    api->sys_free(cls_name);
    return ok;
}

static BOOL wmi_query_rtp_state(const WmiApi *api, IWbemServices *svc, BSTR query_lang,
                                BSTR query_str, BOOL *rtp_on, BOOL *tp_on) {
    IEnumWbemClassObject *en = NULL;
    IWbemClassObject *obj = NULL;
    HRESULT hr = IWbemServices_ExecQuery(
        svc, query_lang, query_str,
        WBEM_FLAG_FORWARD_ONLY | WBEM_FLAG_RETURN_IMMEDIATELY, NULL, &en);
    if (FAILED(hr) || !en) {
        log_write_hex("wmi ExecQuery failed hr=", (DWORD)hr);
        return FALSE;
    }

    ULONG returned = 0;
    hr = IEnumWbemClassObject_Next(en, 3000, 1, &obj, &returned);
    IEnumWbemClassObject_Release(en);
    if (FAILED(hr) || returned == 0 || !obj) {
        log_write_hex("wmi Next failed hr=", (DWORD)hr);
        return FALSE;
    }

    VARIANT v_rtp;
    VARIANT v_tp;
    ZeroMemory(&v_rtp, sizeof(v_rtp));
    ZeroMemory(&v_tp, sizeof(v_tp));
    IWbemClassObject_Get(obj, L"RealTimeProtectionEnabled", 0, &v_rtp, NULL, NULL);
    IWbemClassObject_Get(obj, L"IsTamperProtected", 0, &v_tp, NULL, NULL);
    IWbemClassObject_Release(obj);

    *rtp_on = (v_rtp.vt == VT_BOOL && v_rtp.boolVal == VARIANT_TRUE);
    *tp_on = (v_tp.vt == VT_BOOL && v_tp.boolVal == VARIANT_TRUE);
    api->var_clear(&v_rtp);
    api->var_clear(&v_tp);
    return TRUE;
}

static DWORD wmi_poll_verify(const WmiApi *api, IWbemServices *svc, BOOL disable) {
    BSTR query_lang = api->sys_alloc(L"WQL");
    BSTR query_str =
        api->sys_alloc(L"SELECT RealTimeProtectionEnabled, IsTamperProtected "
                       L"FROM MSFT_MpComputerStatus");
    DWORD result = EXIT_VERIFY_FAILED;
    if (!query_lang || !query_str) {
        goto done;
    }

    /* MsMpEng commits RTP state in 1-2 s; poll up to 6 s total. */
    for (int attempt = 0; attempt < 24; attempt++) {
        if (attempt > 0) {
            Sleep(250);
        }
        /* Re-issue Set once on enable if policy cache was still flushing. */
        if (!disable && attempt == 8) {
            wmi_exec_set(api, svc, FALSE);
        }
        BOOL rtp_on = FALSE;
        BOOL tp_on = FALSE;
        if (!wmi_query_rtp_state(api, svc, query_lang, query_str, &rtp_on, &tp_on)) {
            break;
        }
        if (disable && tp_on && rtp_on) {
            log_write("wmi verify blocked by tamper protection");
            result = EXIT_TAMPER_LOCKED;
            break;
        }
        if (rtp_on == !disable) {
            log_write_u32("wmi verify ok on attempt=", (DWORD)attempt);
            result = EXIT_OK;
            break;
        }
    }
    if (result == EXIT_VERIFY_FAILED) {
        log_write("wmi verify timed out after 6s");
    }

done:
    api->sys_free(query_str);
    api->sys_free(query_lang);
    return result;
}

DWORD wmi_apply_and_verify(BOOL disable) {
    WmiApi api;
    BOOL com_init = FALSE;
    DWORD result = EXIT_VERIFY_FAILED;

    if (!wmi_load_api(&api)) {
        wmi_unload_api(&api, FALSE);
        return EXIT_VERIFY_FAILED;
    }
    IWbemServices *svc = wmi_connect(&api, &com_init);
    if (svc) {
        if (wmi_exec_set(&api, svc, disable)) {
            result = wmi_poll_verify(&api, svc, disable);
        }
        IWbemServices_Release(svc);
    }
    wmi_unload_api(&api, com_init);
    return result;
}
