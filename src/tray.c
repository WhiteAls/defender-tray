#include "tray.h"
#include "i18n.h"
#include "log.h"
#include "resource.h"
#include "strutil.h"
#include "version.h"
#include <shellapi.h>

#define TRAY_ICON_ID 1u

static const WORD kIconRes[4] = {
    IDI_SHIELD_ON,
    IDI_SHIELD_OFF,
    IDI_SHIELD_LOCKED,
    IDI_SHIELD_BUSY,
};

void trim_working_set(void) {
    SetProcessWorkingSetSize(GetCurrentProcess(), (SIZE_T)-1, (SIZE_T)-1);
}

static HBITMAP create_uac_shield_bitmap(int cx, int cy) {
    SHSTOCKICONINFO sii;
    ZeroMemory(&sii, sizeof(sii));
    sii.cbSize = sizeof(sii);
    if (FAILED(SHGetStockIconInfo(SIID_SHIELD, SHGSI_ICON | SHGSI_SMALLICON, &sii)) ||
        !sii.hIcon) {
        return NULL;
    }

    BITMAPINFO bmi;
    ZeroMemory(&bmi, sizeof(bmi));
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = cx;
    bmi.bmiHeader.biHeight = -cy;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void *bits = NULL;
    HDC hdc = CreateCompatibleDC(NULL);
    HBITMAP bmp = CreateDIBSection(hdc, &bmi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (hdc && bmp) {
        HGDIOBJ old = SelectObject(hdc, bmp);
        DrawIconEx(hdc, 0, 0, sii.hIcon, cx, cy, 0, NULL, DI_NORMAL);
        SelectObject(hdc, old);
    } else if (bmp) {
        DeleteObject(bmp);
        bmp = NULL;
    }
    if (hdc) {
        DeleteDC(hdc);
    }
    DestroyIcon(sii.hIcon);
    return bmp;
}

void tray_load_icons(AppState *app) {
    int cx = GetSystemMetrics(SM_CXSMICON);
    int cy = GetSystemMetrics(SM_CYSMICON);
    for (int i = 0; i < 4; i++) {
        app->icons[i] = (HICON)LoadImageW(app->inst, MAKEINTRESOURCEW(kIconRes[i]),
                                          IMAGE_ICON, cx, cy, LR_DEFAULTCOLOR);
    }
    if (!app->elevated) {
        app->shield_bmp = create_uac_shield_bitmap(cx, cy);
    }
}

void tray_free_icons(AppState *app) {
    for (int i = 0; i < 4; i++) {
        if (app->icons[i]) {
            DestroyIcon(app->icons[i]);
        }
    }
    if (app->shield_bmp) {
        DeleteObject(app->shield_bmp);
    }
}

static NOTIFYICONDATAW make_nid(HWND hwnd, UINT flags) {
    NOTIFYICONDATAW nid;
    ZeroMemory(&nid, sizeof(nid));
    nid.cbSize = sizeof(nid);
    nid.hWnd = hwnd;
    nid.uID = TRAY_ICON_ID;
    nid.uFlags = flags;
    return nid;
}

static const wchar_t *state_tooltip(const AppState *app) {
    const DefenderStatus *st = &app->status;
    if (!st->service_running) {
        return i18n_str(STR_TIP_SERVICE_STOPPED);
    }
    if (st->state == DEF_STATE_OFF) {
        if (st->policy_disabled && !st->tamper_protected) {
            return i18n_str(app->elevated ? STR_TIP_OFF_POLICY_ADMIN
                                          : STR_TIP_OFF_POLICY);
        }
        return i18n_str(st->tamper_protected ? STR_TIP_OFF_TEMP : STR_TIP_OFF);
    }
    if (st->state == DEF_STATE_TAMPER_LOCKED) {
        return i18n_str(STR_TIP_TAMPER);
    }
    return i18n_str(app->elevated ? STR_TIP_ON_ADMIN : STR_TIP_ON);
}

void tray_update_icon(const AppState *app, BOOL add_mode) {
    NOTIFYICONDATAW nid = make_nid(app->hwnd, NIF_MESSAGE | NIF_ICON | NIF_TIP);
    nid.uCallbackMessage = WM_TRAYICON;
    nid.hIcon = app->switching ? app->icons[3] : app->icons[app->status.state];
    wstr_copy(nid.szTip, 128,
              app->switching ? i18n_str(STR_TIP_BUSY) : state_tooltip(app));
    if (!Shell_NotifyIconW(add_mode ? NIM_ADD : NIM_MODIFY, &nid) && add_mode) {
        log_write_u32("Shell_NotifyIconW NIM_ADD failed err=", GetLastError());
    }
}

void tray_remove_icon(HWND hwnd) {
    NOTIFYICONDATAW nid = make_nid(hwnd, 0);
    Shell_NotifyIconW(NIM_DELETE, &nid);
}

static void show_balloon(HWND hwnd, StrId title, StrId body, DWORD flags) {
    NOTIFYICONDATAW nid = make_nid(hwnd, NIF_INFO);
    nid.dwInfoFlags = flags | NIIF_NOSOUND;
    wstr_copy(nid.szInfoTitle, 64, i18n_str(title));
    wstr_copy(nid.szInfo, 256, i18n_str(body));
    Shell_NotifyIconW(NIM_MODIFY, &nid);
}

void tray_show_startup_balloon(const AppState *app) {
    if (app->status.state == DEF_STATE_TAMPER_LOCKED) {
        show_balloon(app->hwnd, STR_START_TAMPER_TITLE, STR_START_TAMPER_BODY,
                     NIIF_WARNING);
        return;
    }
    if (app->status.state == DEF_STATE_OFF) {
        show_balloon(app->hwnd,
                     app->elevated ? STR_START_OFF_TITLE_ADMIN : STR_START_OFF_TITLE,
                     STR_START_OFF_BODY, NIIF_INFO);
        return;
    }
    show_balloon(
        app->hwnd, app->elevated ? STR_START_ON_TITLE_ADMIN : STR_START_ON_TITLE,
        app->elevated ? STR_START_ON_BODY_ADMIN : STR_START_ON_BODY, NIIF_INFO);
}

void tray_refresh_status(AppState *app, BOOL force_redraw) {
    DefenderStatus next;
    query_defender_status(&next);
    BOOL changed = force_redraw || next.state != app->status.state ||
                   next.service_running != app->status.service_running ||
                   next.tamper_protected != app->status.tamper_protected ||
                   next.policy_disabled != app->status.policy_disabled;
    app->status = next;
    if (changed) {
        tray_update_icon(app, FALSE);
        trim_working_set();
    }
}

static void open_tamper_settings(void) {
    ShellExecuteW(NULL, L"open", L"windowsdefender://threatsettings", NULL, NULL,
                  SW_SHOWNORMAL);
}

static void open_log_file(void) {
    wchar_t path[MAX_PATH];
    if (!get_log_path(path, MAX_PATH)) {
        return;
    }
    log_write("log opened from tray menu");
    ShellExecuteW(NULL, L"open", path, NULL, NULL, SW_SHOWNORMAL);
}

static void restart_as_admin(AppState *app) {
    SHELLEXECUTEINFOW sei;
    ZeroMemory(&sei, sizeof(sei));
    sei.cbSize = sizeof(sei);
    sei.hwnd = app->hwnd;
    sei.lpVerb = L"runas";
    sei.lpFile = app->exe_path;
    sei.lpParameters = CLI_ARG_ELEVATED;
    sei.nShow = SW_SHOWNORMAL;

    if (!ShellExecuteExW(&sei)) {
        DWORD err = GetLastError();
        if (err != ERROR_CANCELLED) {
            log_write_u32("restart_as_admin failed err=", err);
        }
        return;
    }
    log_write("restarting as admin");
    if (app->mutex) {
        ReleaseMutex(app->mutex);
    }
    PostQuitMessage(0);
}

static DWORD run_elevated_worker(const AppState *app, WorkerAction action) {
    SECURITY_ATTRIBUTES sa;
    HANDLE h_read = NULL;
    HANDLE h_write = NULL;
    ZeroMemory(&sa, sizeof(sa));
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;

    if (!CreatePipe(&h_read, &h_write, &sa, 0)) {
        log_write_u32("CreatePipe failed err=", GetLastError());
        return EXIT_VERIFY_FAILED;
    }
    SetHandleInformation(h_write, HANDLE_FLAG_INHERIT, 0);

    WorkerPacket pkt = {WORKER_MAGIC, (DWORD)action};
    DWORD written = 0;
    BOOL wrote =
        WriteFile(h_write, &pkt, sizeof(pkt), &written, NULL) && written == sizeof(pkt);
    CloseHandle(h_write);
    if (!wrote) {
        CloseHandle(h_read);
        return EXIT_VERIFY_FAILED;
    }

    wchar_t cmd[MAX_PATH + 32];
    size_t pos = 0;
    wstr_append(cmd, MAX_PATH + 32, &pos, L"\"");
    wstr_append(cmd, MAX_PATH + 32, &pos, app->exe_path);
    wstr_append(cmd, MAX_PATH + 32, &pos, L"\" " CLI_ARG_WORKER);

    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    ZeroMemory(&si, sizeof(si));
    ZeroMemory(&pi, sizeof(pi));
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = h_read;
    si.hStdOutput = INVALID_HANDLE_VALUE;
    si.hStdError = INVALID_HANDLE_VALUE;

    BOOL ok = CreateProcessW(app->exe_path, cmd, NULL, NULL, TRUE, CREATE_NO_WINDOW,
                             NULL, NULL, &si, &pi);
    CloseHandle(h_read);
    if (!ok) {
        log_write_u32("worker CreateProcessW failed err=", GetLastError());
        return EXIT_VERIFY_FAILED;
    }

    DWORD rc = wait_process(pi.hProcess, 25000, EXIT_VERIFY_FAILED,
                            "worker process timed out");
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return rc;
}

static DWORD run_uac_action(const AppState *app, const wchar_t *arg) {
    SHELLEXECUTEINFOW sei;
    ZeroMemory(&sei, sizeof(sei));
    sei.cbSize = sizeof(sei);
    sei.fMask = SEE_MASK_NOCLOSEPROCESS;
    sei.hwnd = app->hwnd;
    sei.lpVerb = L"runas";
    sei.lpFile = app->exe_path;
    sei.lpParameters = arg;
    sei.nShow = SW_HIDE;

    if (!ShellExecuteExW(&sei)) {
        DWORD err = GetLastError();
        if (err == ERROR_CANCELLED) {
            return EXIT_NEED_ADMIN;
        }
        log_write_u32("run_uac_action failed err=", err);
        return EXIT_VERIFY_FAILED;
    }
    if (!sei.hProcess) {
        return EXIT_VERIFY_FAILED;
    }
    DWORD rc =
        wait_process(sei.hProcess, 25000, EXIT_VERIFY_FAILED, "uac worker timed out");
    CloseHandle(sei.hProcess);
    return rc;
}

static DWORD run_action(const AppState *app, WorkerAction action,
                        const wchar_t *uac_arg) {
    if (app->elevated) {
        return run_elevated_worker(app, action);
    }
    return run_uac_action(app, uac_arg);
}

static void handle_toggle(AppState *app) {
    tray_refresh_status(app, FALSE);
    if (app->status.state == DEF_STATE_TAMPER_LOCKED) {
        show_balloon(app->hwnd, STR_BALLOON_TAMPER_TITLE, STR_BALLOON_TAMPER_BODY,
                     NIIF_WARNING);
        open_tamper_settings();
        return;
    }

    BOOL want_disable = (app->status.state == DEF_STATE_ON);
    app->switching = TRUE;
    tray_update_icon(app, FALSE);
    DWORD rc = run_action(app, want_disable ? ACT_DISABLE : ACT_ENABLE,
                          want_disable ? CLI_ARG_DISABLE : CLI_ARG_ENABLE);
    app->switching = FALSE;
    tray_refresh_status(app, TRUE);

    if (rc == EXIT_OK) {
        show_balloon(app->hwnd, STR_BALLOON_DEFENDER_TITLE,
                     want_disable ? STR_BALLOON_DISABLED : STR_BALLOON_ENABLED,
                     NIIF_INFO);
    } else if (rc == EXIT_TAMPER_LOCKED) {
        show_balloon(app->hwnd, STR_BALLOON_TAMPER_BLOCKED_TITLE,
                     STR_BALLOON_TAMPER_BLOCKED_BODY, NIIF_WARNING);
        open_tamper_settings();
    } else if (rc != EXIT_NEED_ADMIN) {
        show_balloon(app->hwnd, STR_BALLOON_TOGGLE_ERR_TITLE,
                     STR_BALLOON_TOGGLE_ERR_BODY, NIIF_ERROR);
    }
}

static void handle_autostart_toggle(AppState *app) {
    BOOL installed = is_autostart_installed();
    DWORD rc =
        run_action(app, installed ? ACT_UNINSTALL_AUTOSTART : ACT_INSTALL_AUTOSTART,
                   installed ? CLI_ARG_UNINSTALL_AUTO : CLI_ARG_INSTALL_AUTO);

    if (rc == EXIT_OK) {
        show_balloon(app->hwnd, STR_BALLOON_AUTO_TITLE,
                     installed ? STR_BALLOON_AUTO_REMOVED : STR_BALLOON_AUTO_INSTALLED,
                     NIIF_INFO);
    } else if (rc != EXIT_NEED_ADMIN) {
        show_balloon(app->hwnd, STR_BALLOON_AUTO_ERR_TITLE, STR_BALLOON_AUTO_ERR_BODY,
                     NIIF_ERROR);
    }
}

static void set_menu_bitmap(HMENU menu, UINT item_id, HBITMAP bmp) {
    if (!bmp) {
        return;
    }
    MENUITEMINFOW mii;
    ZeroMemory(&mii, sizeof(mii));
    mii.cbSize = sizeof(mii);
    mii.fMask = MIIM_BITMAP;
    mii.hbmpItem = bmp;
    SetMenuItemInfoW(menu, item_id, FALSE, &mii);
}

static HMENU build_language_submenu(void) {
    HMENU sub = CreatePopupMenu();
    if (!sub) {
        return NULL;
    }
    BOOL is_auto = i18n_is_auto();
    size_t cur = i18n_current_index();
    size_t count = i18n_count();

    AppendMenuW(sub, MF_STRING | (is_auto ? MF_CHECKED : MF_UNCHECKED), IDM_LANG_AUTO,
                i18n_str(STR_MENU_LANG_AUTO));
    AppendMenuW(sub, MF_SEPARATOR, 0, NULL);
    for (size_t i = 0; i < count; i++) {
        UINT flags = MF_STRING | ((!is_auto && i == cur) ? MF_CHECKED : 0);
        AppendMenuW(sub, flags, (UINT_PTR)(IDM_LANG_BASE + i), i18n_locale_name(i));
    }
    return sub;
}

static void pick_menu_labels(const AppState *app, const wchar_t **status_lbl,
                             const wchar_t **action_lbl) {
    if (app->status.state == DEF_STATE_OFF) {
        *status_lbl =
            i18n_str(app->elevated ? STR_MENU_STATUS_OFF_ADMIN : STR_MENU_STATUS_OFF);
        *action_lbl = i18n_str(STR_MENU_ENABLE);
        return;
    }
    if (app->status.state == DEF_STATE_TAMPER_LOCKED) {
        *status_lbl = i18n_str(STR_MENU_STATUS_TAMPER);
        *action_lbl = i18n_str(STR_MENU_OPEN_TAMPER);
        return;
    }
    *status_lbl =
        i18n_str(app->elevated ? STR_MENU_STATUS_ON_ADMIN : STR_MENU_STATUS_ON);
    *action_lbl = i18n_str(STR_MENU_DISABLE);
}

void tray_show_menu(AppState *app) {
    tray_refresh_status(app, FALSE);
    HMENU menu = CreatePopupMenu();
    if (!menu) {
        return;
    }

    const wchar_t *status_lbl = NULL;
    const wchar_t *action_lbl = NULL;
    pick_menu_labels(app, &status_lbl, &action_lbl);

    BOOL toggle_needs_admin =
        !app->elevated && app->status.state != DEF_STATE_TAMPER_LOCKED;

    AppendMenuW(menu, MF_STRING | MF_GRAYED, IDM_VERSION,
                L"Defender Tray " APP_VERSION_WSTR);
    AppendMenuW(menu, MF_STRING | MF_GRAYED, IDM_STATUS, status_lbl);
    AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(menu, MF_STRING, IDM_TOGGLE, action_lbl);
    SetMenuDefaultItem(menu, IDM_TOGGLE, FALSE);
    if (toggle_needs_admin) {
        set_menu_bitmap(menu, IDM_TOGGLE, app->shield_bmp);
    }
    if (!app->elevated) {
        AppendMenuW(menu, MF_STRING, IDM_ELEVATE, i18n_str(STR_MENU_ELEVATE));
        set_menu_bitmap(menu, IDM_ELEVATE, app->shield_bmp);
    }
    AppendMenuW(menu, MF_STRING, IDM_OPEN_SECURITY, i18n_str(STR_MENU_OPEN_SECURITY));
    AppendMenuW(menu, MF_SEPARATOR, 0, NULL);

    UINT auto_flags =
        MF_STRING | (is_autostart_installed() ? MF_CHECKED : MF_UNCHECKED);
    AppendMenuW(menu, auto_flags, IDM_AUTOSTART, i18n_str(STR_MENU_AUTOSTART));
    if (!app->elevated) {
        set_menu_bitmap(menu, IDM_AUTOSTART, app->shield_bmp);
    }

    HMENU lang_menu = build_language_submenu();
    if (lang_menu) {
        AppendMenuW(menu, MF_POPUP, (UINT_PTR)lang_menu, i18n_str(STR_MENU_LANGUAGE));
    }
    AppendMenuW(menu, MF_STRING, IDM_OPEN_LOG, i18n_str(STR_MENU_OPEN_LOG));
    AppendMenuW(menu, MF_STRING, IDM_REFRESH, i18n_str(STR_MENU_REFRESH));
    AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(menu, MF_STRING, IDM_EXIT, i18n_str(STR_MENU_EXIT));

    POINT pt;
    GetCursorPos(&pt);
    SetForegroundWindow(app->hwnd);
    /* TPM_RETURNCMD ensures actions run only via this UIPI-isolated menu. */
    UINT cmd = (UINT)TrackPopupMenu(
        menu, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_BOTTOMALIGN | TPM_LEFTALIGN, pt.x,
        pt.y, 0, app->hwnd, NULL);
    PostMessageW(app->hwnd, WM_NULL, 0, 0);
    DestroyMenu(menu);

    if (cmd == IDM_LANG_AUTO) {
        i18n_set_auto();
        tray_update_icon(app, FALSE);
    } else if (cmd >= IDM_LANG_BASE && cmd < IDM_LANG_BASE + i18n_count()) {
        i18n_set_locale((size_t)(cmd - IDM_LANG_BASE));
        tray_update_icon(app, FALSE);
    } else {
        switch (cmd) {
        case IDM_TOGGLE:
            handle_toggle(app);
            break;
        case IDM_ELEVATE:
            restart_as_admin(app);
            break;
        case IDM_OPEN_SECURITY:
            open_tamper_settings();
            break;
        case IDM_AUTOSTART:
            handle_autostart_toggle(app);
            break;
        case IDM_OPEN_LOG:
            open_log_file();
            break;
        case IDM_REFRESH:
            tray_refresh_status(app, TRUE);
            break;
        case IDM_EXIT:
            PostQuitMessage(0);
            break;
        default:
            break;
        }
    }
    trim_working_set();
}
