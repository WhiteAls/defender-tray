#include "defender.h"
#include "log.h"

static DWORD worker_set_defender(BOOL disable) {
    log_write(disable ? "toggle start: disable" : "toggle start: enable");
    if (disable && is_tamper_protected()) {
        log_write("toggle aborted: tamper protection active");
        return EXIT_TAMPER_LOCKED;
    }

    if (!write_policy_keys(disable)) {
        return EXIT_REG_FAILED;
    }

    if (!disable) {
        /* Give MsMpEng time to observe policy removal before WMI Set. */
        Sleep(200);
    }

    DWORD rc = wmi_apply_and_verify(disable);
    if (rc != EXIT_OK && disable) {
        log_write("rolling back disable policy after verify failure");
        write_policy_keys(FALSE);
    }
    log_write_u32("toggle finish rc=", rc);
    return rc;
}

DWORD worker_run_action(WorkerAction action, const wchar_t *exe_path) {
    if (!is_process_elevated()) {
        return EXIT_NEED_ADMIN;
    }
    switch (action) {
    case ACT_DISABLE:
        return worker_set_defender(TRUE);
    case ACT_ENABLE:
        return worker_set_defender(FALSE);
    case ACT_INSTALL_AUTOSTART:
        return worker_set_autostart(TRUE, exe_path);
    case ACT_UNINSTALL_AUTOSTART:
        return worker_set_autostart(FALSE, exe_path);
    default:
        return EXIT_ARGS;
    }
}

DWORD worker_run_from_stdin(const wchar_t *exe_path) {
    if (!is_process_elevated()) {
        return EXIT_NEED_ADMIN;
    }
    HANDLE h_in = GetStdHandle(STD_INPUT_HANDLE);
    if (!h_in || h_in == INVALID_HANDLE_VALUE || GetFileType(h_in) != FILE_TYPE_PIPE) {
        log_write("worker rejected: stdin is not a pipe");
        return EXIT_ARGS;
    }
    WorkerPacket pkt;
    DWORD read_bytes = 0;
    ZeroMemory(&pkt, sizeof(pkt));
    if (!ReadFile(h_in, &pkt, sizeof(pkt), &read_bytes, NULL) ||
        read_bytes != sizeof(pkt) || pkt.magic != WORKER_MAGIC) {
        log_write("worker rejected: invalid packet");
        return EXIT_ARGS;
    }
    return worker_run_action((WorkerAction)pkt.action, exe_path);
}
