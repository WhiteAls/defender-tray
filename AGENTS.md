<!-- SPDX-License-Identifier: MIT -->

# AGENTS.md

Canonical guidance for coding agents in `defender-tray`. `CLAUDE.md` imports `@AGENTS.md`; update this file in the same change whenever cross-file invariants or workflows shift.

## Entry Commands

Run `just --list` for all recipes (Windows, MSVC Build Tools, Python 3.11+ stdlib only):

```powershell
just check                                                # full local + CI verification gate
python -m unittest tests.test_gen_i18n.TestGenI18n.<name> # single Python test
```

## Cross-File Invariants

- **Zero-CRT, 5-DLL resident process:** Link only `kernel32`, `user32`, `gdi32`, `shell32`, `advapi32` (enforced by `just check-imports`); keep stack buffers under 2 KB (`HeapAlloc` above) to avoid `__chkstk`. Load COM/WMI (`ole32`/`oleaut32`) only inside the short-lived `--worker` child.
- **Privilege & UIPI boundary:** Privileged actions require an elevated token (`EXIT_NEED_ADMIN` otherwise). Elevated trays dispatch via `--worker` over an inherited anonymous `stdin` pipe; unprivileged trays invoke one-shot UAC (`runas`). Execute tray actions only from the `TPM_RETURNCMD` popup menu (no `WM_COMMAND` handler, no double-click toggle).
- **Generated i18n:** Never hand-edit `src/i18n_gen.h`; edit `locales/*.json` and run `just i18n`.
- **MSVC `/analyze` & `cmd.exe` traps:** Close `CreateProcessW` handles in the calling function (`C6335`) and array-held handles through a pointer helper (`C6001`). Never place `if not exist build mkdir build && ...` in a `cmd.exe /c` chain in `justfile`.

## Scope Boundaries

- Keep `README.md` and `README.ru.md` in sync when CLI output, controls, or icons change.
- Ask before changing the `--status` JSON schema, `DefenderTray` Task Scheduler name, `HKCU\Software\DefenderTray` registry key, or adding external dependencies.
