#include "defender.h"
#include "log.h"
#include "strutil.h"

static DWORD run_schtasks(wchar_t *cmd_line) {
    wchar_t app_path[MAX_PATH];
    UINT n = GetSystemDirectoryW(app_path, MAX_PATH);
    if (n == 0 || n + 14 >= MAX_PATH) {
        return EXIT_TASK_FAILED;
    }
    size_t pos = (size_t)n;
    wstr_append(app_path, MAX_PATH, &pos, L"\\schtasks.exe");

    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    ZeroMemory(&si, sizeof(si));
    ZeroMemory(&pi, sizeof(pi));
    si.cb = sizeof(si);

    /* Explicit System32 path avoids executable search-order hijack at High IL. */
    if (!CreateProcessW(app_path, cmd_line, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL,
                        NULL, &si, &pi)) {
        log_write_u32("schtasks spawn failed err=", GetLastError());
        return EXIT_TASK_FAILED;
    }
    DWORD code =
        wait_process(pi.hProcess, 15000, EXIT_TASK_FAILED, "schtasks timed out");
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    log_write_u32("schtasks exit=", code);
    return (code == 0) ? EXIT_OK : EXIT_TASK_FAILED;
}

static BOOL write_task_xml(const wchar_t *xml_path, const wchar_t *exe_path) {
    static const wchar_t XML_HEAD[] =
        L"\xFEFF<?xml version=\"1.0\" encoding=\"UTF-16\"?>\r\n"
        L"<Task version=\"1.2\" "
        L"xmlns=\"http://schemas.microsoft.com/windows/2004/02/mit/task\">\r\n"
        L"  <Triggers><LogonTrigger><Enabled>true</Enabled>"
        L"</LogonTrigger></Triggers>\r\n"
        L"  <Principals><Principal id=\"Author\">"
        L"<LogonType>InteractiveToken</LogonType>"
        L"<RunLevel>HighestAvailable</RunLevel>"
        L"</Principal></Principals>\r\n"
        L"  <Settings>\r\n"
        L"    <MultipleInstancesPolicy>IgnoreNew</MultipleInstancesPolicy>\r\n"
        L"    <DisallowStartIfOnBatteries>false</DisallowStartIfOnBatteries>\r\n"
        L"    <StopIfGoingOnBatteries>false</StopIfGoingOnBatteries>\r\n"
        L"    <AllowHardTerminate>true</AllowHardTerminate>\r\n"
        L"    <StartWhenAvailable>true</StartWhenAvailable>\r\n"
        L"    <ExecutionTimeLimit>PT0S</ExecutionTimeLimit>\r\n"
        L"    <AllowStartOnDemand>true</AllowStartOnDemand>\r\n"
        L"    <Enabled>true</Enabled>\r\n"
        L"  </Settings>\r\n"
        L"  <Actions Context=\"Author\"><Exec><Command>";
    static const wchar_t XML_TAIL[] = L"</Command></Exec></Actions>\r\n</Task>\r\n";

    size_t xml_cap = 2048;
    wchar_t *xml = (wchar_t *)HeapAlloc(GetProcessHeap(), 0, xml_cap * sizeof(wchar_t));
    if (!xml) {
        return FALSE;
    }
    size_t pos = 0;
    wstr_append(xml, xml_cap, &pos, XML_HEAD);
    xml_append_escaped(xml, xml_cap, &pos, exe_path);
    wstr_append(xml, xml_cap, &pos, XML_TAIL);

    HANDLE hf = CreateFileW(xml_path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                            FILE_ATTRIBUTE_TEMPORARY, NULL);
    if (hf == INVALID_HANDLE_VALUE) {
        HeapFree(GetProcessHeap(), 0, xml);
        return FALSE;
    }
    DWORD written = 0;
    DWORD bytes = (DWORD)(pos * sizeof(wchar_t));
    BOOL ok = WriteFile(hf, xml, bytes, &written, NULL) && written == bytes;
    CloseHandle(hf);
    HeapFree(GetProcessHeap(), 0, xml);
    return ok;
}

DWORD worker_set_autostart(BOOL install, const wchar_t *exe_path) {
    log_write(install ? "autostart: install" : "autostart: uninstall");

    if (!install) {
        wchar_t cmd[] = L"schtasks.exe /Delete /TN \"" AUTOSTART_TASK_NAME L"\" /F";
        return run_schtasks(cmd);
    }

    wchar_t temp_dir[MAX_PATH];
    wchar_t xml_path[MAX_PATH];
    if (GetTempPathW(MAX_PATH, temp_dir) == 0) {
        return EXIT_TASK_FAILED;
    }
    if (GetTempFileNameW(temp_dir, L"dft", 0, xml_path) == 0) {
        return EXIT_TASK_FAILED;
    }
    if (!write_task_xml(xml_path, exe_path)) {
        DeleteFileW(xml_path);
        return EXIT_TASK_FAILED;
    }

    wchar_t cmd[MAX_PATH + 128];
    size_t cpos = 0;
    wstr_append(cmd, MAX_PATH + 128, &cpos,
                L"schtasks.exe /Create /TN \"" AUTOSTART_TASK_NAME L"\" /XML \"");
    wstr_append(cmd, MAX_PATH + 128, &cpos, xml_path);
    wstr_append(cmd, MAX_PATH + 128, &cpos, L"\" /F");

    DWORD rc = run_schtasks(cmd);
    DeleteFileW(xml_path);
    return rc;
}
