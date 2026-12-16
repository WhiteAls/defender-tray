#ifndef DEFENDER_TRAY_DEFENDER_H
#define DEFENDER_TRAY_DEFENDER_H

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#define KEY_DEF_FEATURES L"SOFTWARE\\Microsoft\\Windows Defender\\Features"
#define KEY_DEF_RTP L"SOFTWARE\\Microsoft\\Windows Defender\\Real-Time Protection"
#define AUTOSTART_TASK_NAME L"DefenderTray"

#define CLI_ARG_STATUS L"--status"
#define CLI_ARG_ELEVATED L"--elevated"
#define CLI_ARG_WORKER L"--worker"
#define CLI_ARG_DISABLE L"--disable"
#define CLI_ARG_ENABLE L"--enable"
#define CLI_ARG_INSTALL_AUTO L"--install-autostart"
#define CLI_ARG_UNINSTALL_AUTO L"--uninstall-autostart"

typedef enum DefenderState {
    DEF_STATE_ON = 0,
    DEF_STATE_OFF = 1,
    DEF_STATE_TAMPER_LOCKED = 2
} DefenderState;

typedef struct DefenderStatus {
    DefenderState state;
    BOOL service_running;
    BOOL tamper_protected;
    BOOL policy_disabled;
} DefenderStatus;

#define WORKER_MAGIC 0x44465452u

typedef enum WorkerAction {
    ACT_DISABLE = 1,
    ACT_ENABLE = 2,
    ACT_INSTALL_AUTOSTART = 3,
    ACT_UNINSTALL_AUTOSTART = 4
} WorkerAction;

typedef struct WorkerPacket {
    DWORD magic;
    DWORD action;
} WorkerPacket;

enum WorkerExitCode {
    EXIT_OK = 0,
    EXIT_ARGS = 1,
    EXIT_NEED_ADMIN = 2,
    EXIT_TAMPER_LOCKED = 3,
    EXIT_REG_FAILED = 4,
    EXIT_VERIFY_FAILED = 5,
    EXIT_TASK_FAILED = 6
};

DefenderState resolve_defender_state(BOOL service_running, BOOL tamper_protected,
                                     BOOL rt_disabled, BOOL policy_disabled);
BOOL is_process_elevated(void);
BOOL is_tamper_protected(void);
void query_defender_status(DefenderStatus *out);
BOOL is_autostart_installed(void);
BOOL write_policy_keys(BOOL disable);
DWORD wait_process(HANDLE h_proc, DWORD timeout_ms, DWORD fallback_rc, const char *tag);
DWORD wmi_apply_and_verify(BOOL disable);
DWORD worker_set_autostart(BOOL install, const wchar_t *exe_path);
DWORD worker_run_action(WorkerAction action, const wchar_t *exe_path);
DWORD worker_run_from_stdin(const wchar_t *exe_path);

#endif
