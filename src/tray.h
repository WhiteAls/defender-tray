#ifndef DEFENDER_TRAY_TRAY_H
#define DEFENDER_TRAY_TRAY_H

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "defender.h"

#define WM_TRAYICON (WM_APP + 1)

typedef struct AppState {
    HINSTANCE inst;
    HWND hwnd;
    HANDLE mutex;
    HICON icons[4];
    HBITMAP shield_bmp;
    UINT msg_taskbar_created;
    DefenderStatus status;
    BOOL elevated;
    BOOL switching;
    wchar_t exe_path[MAX_PATH];
} AppState;

void trim_working_set(void);
void tray_load_icons(AppState *app);
void tray_free_icons(AppState *app);
void tray_update_icon(const AppState *app, BOOL add_mode);
void tray_remove_icon(HWND hwnd);
void tray_show_startup_balloon(const AppState *app);
void tray_refresh_status(AppState *app, BOOL force_redraw);
void tray_show_menu(AppState *app);

#endif
