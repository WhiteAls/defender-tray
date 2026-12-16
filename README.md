# Defender Tray

[Русская версия](README.ru.md)

Ultra-minimal Windows system tray utility to enable or persistently disable Microsoft Defender Antivirus. Written in pure Win32 C17 with no CRT and no third-party libraries (~50 KB binary, ~116 KB private working set, 5 core OS DLL imports).

![Defender Tray menu](docs/screenshot-en.png)

Requirements: Windows 10 or Windows 11 (x64). Building requires Visual Studio Build Tools (MSVC) and [`just`](https://github.com/casey/just).

## Build and Run

1. Open `C:\src\defender-tray` and build:

   ```powershell
   just build
   ```

   Run `just --list` to see all available commands.

2. Launch `build\defender-tray.exe`. A silent startup notification shows the current state and controls.

## One-Time Tamper Protection Setup

Microsoft Defender ignores registry policies and WMI calls while Tamper Protection is enabled, and Windows prevents apps from turning it off without MDM/Intune.

1. If the tray icon shows an amber shield with a padlock, click it and select **Open Tamper Protection...**
2. Turn off **Tamper Protection** once manually in Windows Security.
3. The icon turns green automatically, and disabling will now persist across timeouts and reboots.

## Controls

| Action | Result |
| --- | --- |
| Left or right click on tray icon | Opens context menu with status and actions |
| **Disable / Enable Windows Defender** | Toggles protection (uses one-shot UAC when not elevated, instant with no UAC when elevated) |
| **Restart as Administrator** | Prompts UAC once and relaunches elevated so later toggles need no UAC |
| **Autostart** | Installs or removes the elevated `DefenderTray` Task Scheduler logon task (one-shot UAC when not elevated; starts elevated without UAC on logon) |
| **Language** | Switches between `Auto (System)`, `English`, and `Русский` (saved in `HKCU\Software\DefenderTray\Lang`) |
| **Open log** | Opens `%LOCALAPPDATA%\DefenderTray\defender-tray.log` |

## Tray Icons

| Icon | State |
| --- | --- |
| Green shield with checkmark | Real-time protection enabled |
| Red shield with cross | Protection disabled and locked by policy |
| Amber shield with padlock | Tamper Protection active; programmatic toggle blocked |
| Blue shield with dots | Applying protection change |

## Security Model

- Non-admin processes cannot silently toggle Defender: elevated actions enforce an Administrator token (`EXIT_NEED_ADMIN` otherwise), so unprivileged triggers must pass through Windows UAC Secure Desktop.
- Actions execute only when picked inside the tray popup menu (`TrackPopupMenu` with `TPM_RETURNCMD`; no `WM_COMMAND` handler, no spoofable double-click toggle). When running elevated, Windows UIPI blocks non-admin (Medium/Low IL) processes from clicking or injecting input into the High-IL menu, and the short-lived WMI worker receives commands over an inherited anonymous pipe.
- Any process that already has Administrator privileges (High IL) can modify Defender policy/WMI directly; only Windows Tamper Protection protects against High-IL threats.

## Adding a Language

1. Copy `locales/en.json` to `locales/<code>.json`, update `_meta` (`code`, `name`, Windows `PRIMARYLANGID` in `lang_id`), and translate every key.
2. Regenerate `src/i18n_gen.h`:

   ```bat
   python scripts\gen_i18n.py
   ```

3. Validate and build with `just check`.

## Logs and CLI

Startup, toggle attempts, WMI `HRESULT` codes, and errors are written to `%LOCALAPPDATA%\DefenderTray\defender-tray.log` (auto-rotates to `.log.old` at 64 KB; zero disk I/O while idle).

```powershell
defender-tray.exe --status
# {"version":"1.0.0","state":"on","service_running":true,"tamper_protected":false,"policy_disabled":false}
```

Exits `0` on success and non-zero on error. Works with both redirected stdout pipes and interactive consoles.

## License

[MIT](LICENSE)
