#include "defender.h"
#include "i18n.h"
#include "log.h"
#include "strutil.h"
#include "tray.h"
#include "version.h"
#include <shellapi.h>

#define TIMER_POLL_ID 1
#define TIMER_POLL_MS 10000
#define WATCH_COUNT 3

typedef struct RegWatch {
    HKEY key;
    HANDLE event;
    const wchar_t *subkey;
    BOOL subtree;
} RegWatch;

static AppState g_app;

static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == g_app.msg_taskbar_created) {
        tray_update_icon(&g_app, TRUE);
        return 0;
    }
    switch (msg) {
    case WM_TRAYICON:
        switch (LOWORD(lp)) {
        case WM_LBUTTONUP:
        case WM_RBUTTONUP:
        case WM_CONTEXTMENU:
            tray_show_menu(&g_app);
            break;
        default:
            break;
        }
        return 0;
    case WM_ENDSESSION:
        if (wp) {
            tray_remove_icon(hwnd);
        }
        return 0;
    case WM_TIMER:
        if (wp == TIMER_POLL_ID) {
            tray_refresh_status(&g_app, FALSE);
        }
        return 0;
    case WM_DESTROY:
        tray_remove_icon(hwnd);
        PostQuitMessage(0);
        return 0;
    default:
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
}

static BOOL arm_reg_watch(RegWatch *w) {
    if (!w->key) {
        RegOpenKeyExW(HKEY_LOCAL_MACHINE, w->subkey, 0, KEY_NOTIFY | KEY_WOW64_64KEY,
                      &w->key);
    }
    if (!w->key || !w->event) {
        return FALSE;
    }
    ResetEvent(w->event);
    LONG rc = RegNotifyChangeKeyValue(
        w->key, w->subtree, REG_NOTIFY_CHANGE_NAME | REG_NOTIFY_CHANGE_LAST_SET,
        w->event, TRUE);
    if (rc != ERROR_SUCCESS) {
        RegCloseKey(w->key);
        w->key = NULL;
        return FALSE;
    }
    return TRUE;
}

static void write_stdout_line(const char *line) {
    DWORD len = (DWORD)lstrlenA(line);
    DWORD written = 0;
    HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
    if (h && h != INVALID_HANDLE_VALUE && GetFileType(h) != FILE_TYPE_UNKNOWN) {
        WriteFile(h, line, len, &written, NULL);
        return;
    }
    if (AttachConsole(ATTACH_PARENT_PROCESS)) {
        h = GetStdHandle(STD_OUTPUT_HANDLE);
        if (h && h != INVALID_HANDLE_VALUE) {
            WriteFile(h, line, len, &written, NULL);
        }
        FreeConsole();
    }
}

static DWORD handle_cli_status(void) {
    static const char *const STATE_NAMES[3] = {
        "on",
        "off",
        "tamper_locked",
    };
    DefenderStatus st;
    query_defender_status(&st);

    char json[256];
    wsprintfA(
        json,
        "{\"version\":\"%s\",\"state\":\"%s\","
        "\"service_running\":%s,\"tamper_protected\":%s,"
        "\"policy_disabled\":%s}\n",
        APP_VERSION_STR, STATE_NAMES[st.state], st.service_running ? "true" : "false",
        st.tamper_protected ? "true" : "false", st.policy_disabled ? "true" : "false");
    write_stdout_line(json);
    return EXIT_OK;
}

static HANDLE acquire_single_instance(BOOL wait_for_handoff) {
    HANDLE m = CreateMutexW(NULL, FALSE, L"Local\\DefenderTray_SingleInst");
    if (!m) {
        return NULL;
    }
    DWORD wr = WaitForSingleObject(m, wait_for_handoff ? 4000 : 0);
    if (wr == WAIT_OBJECT_0 || wr == WAIT_ABANDONED) {
        return m;
    }
    CloseHandle(m);
    return NULL;
}

static void close_reg_watch(RegWatch *w) {
    if (w->key) {
        RegCloseKey(w->key);
        w->key = NULL;
    }
    if (w->event) {
        CloseHandle(w->event);
        w->event = NULL;
    }
}

static void run_event_loop(void) {
    static const wchar_t *const WATCH_KEYS[WATCH_COUNT] = {
        KEY_DEF_RTP,
        KEY_DEF_FEATURES,
        L"SOFTWARE\\Policies\\Microsoft",
    };
    static const BOOL WATCH_SUBTREE[WATCH_COUNT] = {FALSE, FALSE, TRUE};

    RegWatch watches[WATCH_COUNT];
    HANDLE wait_handles[WATCH_COUNT];
    DWORD wait_count = 0;
    ZeroMemory(watches, sizeof(watches));

    for (int i = 0; i < WATCH_COUNT; i++) {
        watches[i].key = NULL;
        watches[i].event = CreateEventW(NULL, TRUE, FALSE, NULL);
        watches[i].subkey = WATCH_KEYS[i];
        watches[i].subtree = WATCH_SUBTREE[i];
        if (arm_reg_watch(&watches[i])) {
            wait_handles[wait_count++] = watches[i].event;
        }
    }

    trim_working_set();

    MSG msg;
    BOOL running = TRUE;
    while (running) {
        DWORD wr = MsgWaitForMultipleObjects(wait_count, wait_handles, FALSE, INFINITE,
                                             QS_ALLINPUT);
        if (wr == WAIT_FAILED) {
            wait_count = 0;
            continue;
        }
        if (wr < WAIT_OBJECT_0 + wait_count) {
            wait_count = 0;
            for (int i = 0; i < WATCH_COUNT; i++) {
                if (watches[i].event &&
                    WaitForSingleObject(watches[i].event, 0) == WAIT_OBJECT_0) {
                    arm_reg_watch(&watches[i]);
                }
                if (watches[i].key && watches[i].event) {
                    wait_handles[wait_count++] = watches[i].event;
                }
            }
            tray_refresh_status(&g_app, FALSE);
        }
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                running = FALSE;
                break;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    for (int i = 0; i < WATCH_COUNT; i++) {
        close_reg_watch(&watches[i]);
    }
}

static int run_app(HINSTANCE inst) {
    g_app.inst = inst;
    GetModuleFileNameW(NULL, g_app.exe_path, MAX_PATH);

    BOOL handoff = FALSE;
    int argc = 0;
    LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv && argc >= 2) {
        if (wstr_eq(argv[1], CLI_ARG_WORKER)) {
            LocalFree(argv);
            return (int)worker_run_from_stdin(g_app.exe_path);
        }
        if (wstr_eq(argv[1], CLI_ARG_STATUS)) {
            LocalFree(argv);
            return (int)handle_cli_status();
        }
        if (wstr_eq(argv[1], CLI_ARG_DISABLE)) {
            LocalFree(argv);
            return (int)worker_run_action(ACT_DISABLE, g_app.exe_path);
        }
        if (wstr_eq(argv[1], CLI_ARG_ENABLE)) {
            LocalFree(argv);
            return (int)worker_run_action(ACT_ENABLE, g_app.exe_path);
        }
        if (wstr_eq(argv[1], CLI_ARG_INSTALL_AUTO)) {
            LocalFree(argv);
            return (int)worker_run_action(ACT_INSTALL_AUTOSTART, g_app.exe_path);
        }
        if (wstr_eq(argv[1], CLI_ARG_UNINSTALL_AUTO)) {
            LocalFree(argv);
            return (int)worker_run_action(ACT_UNINSTALL_AUTOSTART, g_app.exe_path);
        }
        if (wstr_eq(argv[1], CLI_ARG_ELEVATED)) {
            handoff = TRUE;
        } else {
            LocalFree(argv);
            return EXIT_ARGS;
        }
    }
    if (argv) {
        LocalFree(argv);
    }

    g_app.mutex = acquire_single_instance(handoff);
    if (!g_app.mutex) {
        return 0;
    }

    g_app.elevated = is_process_elevated();
    i18n_init();
    tray_load_icons(&g_app);
    g_app.msg_taskbar_created = RegisterWindowMessageW(L"TaskbarCreated");

    WNDCLASSW wc;
    ZeroMemory(&wc, sizeof(wc));
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = inst;
    wc.lpszClassName = L"DefenderTrayWnd";
    RegisterClassW(&wc);

    g_app.hwnd = CreateWindowExW(0, wc.lpszClassName, L"DefenderTray", 0, 0, 0, 0, 0,
                                 NULL, NULL, inst, NULL);
    if (!g_app.hwnd) {
        tray_free_icons(&g_app);
        ReleaseMutex(g_app.mutex);
        CloseHandle(g_app.mutex);
        return 1;
    }

    /* Allow Medium-IL explorer.exe only to restore the icon after restart. */
    ChangeWindowMessageFilterEx(g_app.hwnd, g_app.msg_taskbar_created, MSGFLT_ALLOW,
                                NULL);

    query_defender_status(&g_app.status);
    log_write_u32(g_app.elevated ? "tray started elevated=1 state="
                                 : "tray started elevated=0 state=",
                  (DWORD)g_app.status.state);
    tray_update_icon(&g_app, TRUE);
    tray_show_startup_balloon(&g_app);
    SetTimer(g_app.hwnd, TIMER_POLL_ID, TIMER_POLL_MS, NULL);

    run_event_loop();

    KillTimer(g_app.hwnd, TIMER_POLL_ID);
    DestroyWindow(g_app.hwnd);
    tray_free_icons(&g_app);
    ReleaseMutex(g_app.mutex);
    CloseHandle(g_app.mutex);
    return 0;
}

void WINAPI wWinMainCRTStartup(void) {
    int rc = run_app(GetModuleHandleW(NULL));
    ExitProcess((UINT)rc);
}
