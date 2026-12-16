# SPDX-License-Identifier: MIT

set windows-shell := ["powershell.exe", "-NoProfile", "-Command"]

vs_req := "Microsoft.VisualStudio.Component.VC.Tools.x86.x64"
vswhere := '${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe'
default_version := `if ($env:APP_VERSION) { $env:APP_VERSION.Trim().TrimStart("v") } else { $v = (git describe --tags --always --dirty 2>$null); if ($v) { $v.Trim().TrimStart("v") } else { "0.0.0-dev" } }`

default:
    @just --list

# Verify local toolchain (MSVC, clang-format, Python) and ensure ruff is installed
setup:
    $ErrorActionPreference = "Stop"; \
    $vsw = "{{vswhere}}"; \
    if (-not (Test-Path $vsw)) { \
        throw "vswhere.exe not found; install Visual Studio Build Tools" \
    }; \
    $vs = & $vsw -latest -products * -requires {{vs_req}} -property installationPath; \
    if (-not $vs) { throw "MSVC C/C++ x64 Build Tools component not found" }; \
    Write-Output "MSVC: $vs"; \
    $cf = (Get-Command clang-format -ErrorAction SilentlyContinue).Source; \
    if (-not $cf) { \
        $cf = & $vsw -latest -products * \
            -find "VC\Tools\Llvm\x64\bin\clang-format.exe" | \
            Select-Object -First 1 \
    }; \
    if (-not $cf) { throw "clang-format.exe not found (install VS LLVM component)" }; \
    Write-Output "clang-format: $(& $cf --version)"; \
    $py = python --version 2>&1; \
    if ($LASTEXITCODE -ne 0) { throw "Python 3.11+ not found on PATH" }; \
    Write-Output "Python: $py"; \
    python -c "import importlib.util as u; exit(not u.find_spec('ruff'))"; \
    if ($LASTEXITCODE -ne 0) { \
        $ErrorActionPreference = "Continue"; \
        python -m pip install --quiet ruff 2>$null; \
        if ($LASTEXITCODE -ne 0) { python -m pip install --user --quiet ruff }; \
        $ErrorActionPreference = "Stop"; \
        if ($LASTEXITCODE -ne 0) { throw "Failed to install ruff via pip" } \
    }; \
    Write-Output "ruff: $(python -m ruff --version)"

# Regenerate src/i18n_gen.h from locales/*.json
i18n:
    python scripts/gen_i18n.py

# Verify locale key parity, UTF-16 limits, and generated header freshness
i18n-check:
    python scripts/gen_i18n.py --check

# Regenerate multi-size PNG-compressed ICO assets
icons:
    python scripts/gen_icons.py

# Check Python formatting and lint rules with ruff
lint-py:
    python -m ruff check scripts tests
    python -m ruff format --check scripts tests

_clang-format *args:
    $ErrorActionPreference = "Stop"; \
    $cf = (Get-Command clang-format -ErrorAction SilentlyContinue).Source; \
    if (-not $cf) { \
        $vsw = "{{vswhere}}"; \
        $cf = & $vsw -latest -products * \
            -find "VC\Tools\Llvm\x64\bin\clang-format.exe" | \
            Select-Object -First 1 \
    }; \
    if (-not $cf) { throw "clang-format.exe not found" }; \
    $files = Get-ChildItem src\*.c, src\*.h, tests\*.c | \
        Where-Object { $_.Name -ne "i18n_gen.h" } | \
        ForEach-Object { $_.FullName }; \
    & $cf {{args}} @files; \
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

# Format C sources with clang-format (excluding generated header)
fmt: (_clang-format "-i")

# Check C formatting with clang-format (excluding generated header)
fmt-check: (_clang-format "--dry-run --Werror")

# Run MSVC /analyze static analysis on all C17 modules
analyze:
    $ErrorActionPreference = "Stop"; \
    $vsw = "{{vswhere}}"; \
    $vs = & $vsw -latest -products * -requires {{vs_req}} -property installationPath; \
    if (-not $vs) { throw "MSVC Build Tools not found" }; \
    $vcvars = Join-Path $vs "VC\Auxiliary\Build\vcvars64.bat"; \
    if (-not (Test-Path build)) { New-Item -ItemType Directory build | Out-Null }; \
    $srcs = "src\strutil.c src\log.c src\i18n.c src\status.c src\wmi.c " + \
        "src\autostart.c src\worker.c src\tray.c src\main.c"; \
    $cmd = "call `"$vcvars`" >nul && " + \
        "cl.exe /nologo /W4 /WX /analyze:only /analyze:external- " + \
        "/external:anglebrackets /external:W0 /std:c17 /utf-8 " + \
        "/DUNICODE /D_UNICODE /Fo:build\ /c $srcs"; \
    cmd.exe /c $cmd; \
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

# Compile and run C and Python unit tests
test:
    $ErrorActionPreference = "Stop"; \
    $vsw = "{{vswhere}}"; \
    $vs = & $vsw -latest -products * -requires {{vs_req}} -property installationPath; \
    if (-not $vs) { throw "MSVC Build Tools not found" }; \
    $vcvars = Join-Path $vs "VC\Auxiliary\Build\vcvars64.bat"; \
    if (-not (Test-Path build)) { New-Item -ItemType Directory build | Out-Null }; \
    $cmd = "call `"$vcvars`" >nul && " + \
        "cl.exe /nologo /W4 /WX /std:c17 /utf-8 /DUNICODE /D_UNICODE " + \
        "/Fo:build\ /Fe:build\test_core.exe " + \
        "tests\test_core.c src\strutil.c src\log.c src\i18n.c src\status.c " + \
        "advapi32.lib user32.lib"; \
    cmd.exe /c $cmd; \
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }; \
    .\build\test_core.exe; \
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }; \
    python -m unittest discover -s tests -v; \
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

# Build zero-CRT x64 C17 release executable with MSVC Build Tools
build version=default_version:
    $ErrorActionPreference = "Stop"; \
    $ver = "{{version}}".Trim().TrimStart("v"); \
    $core = ($ver -split "-")[0]; \
    $p = @($core -split "\."); \
    $maj = if ($p.Count -ge 1 -and $p[0] -match "^\d+$") { $p[0] } else { "0" }; \
    $min = if ($p.Count -ge 2 -and $p[1] -match "^\d+$") { $p[1] } else { "0" }; \
    $pat = if ($p.Count -ge 3 -and $p[2] -match "^\d+$") { $p[2] } else { "0" }; \
    $bld = if ($p.Count -ge 4 -and $p[3] -match "^\d+$") { $p[3] } else { "0" }; \
    $vdefs = "/DAPP_VERSION_STR=\`"$ver\`" /DAPP_VER_MAJOR=$maj " + \
        "/DAPP_VER_MINOR=$min /DAPP_VER_PATCH=$pat /DAPP_VER_BUILD=$bld"; \
    $vsw = "{{vswhere}}"; \
    if (-not (Test-Path $vsw)) { throw "vswhere.exe not found" }; \
    $vs = & $vsw -latest -products * -requires {{vs_req}} -property installationPath; \
    if (-not $vs) { throw "MSVC Build Tools not found" }; \
    $vcvars = Join-Path $vs "VC\Auxiliary\Build\vcvars64.bat"; \
    $cf = "/nologo /W4 /WX /O1 /Os /GS- /Gy /Gw /std:c17 /utf-8 /Fo:build\ /c"; \
    $srcs = "src\strutil.c src\log.c src\i18n.c src\status.c src\wmi.c " + \
        "src\autostart.c src\worker.c src\tray.c src\main.c"; \
    $objs = "build\crt_mini.obj build\strutil.obj build\log.obj build\i18n.obj " + \
        "build\status.obj build\wmi.obj build\autostart.obj build\worker.obj " + \
        "build\tray.obj build\main.obj build\defender_tray.res"; \
    $libs = "kernel32.lib user32.lib gdi32.lib shell32.lib advapi32.lib"; \
    if (-not (Test-Path build)) { New-Item -ItemType Directory build | Out-Null }; \
    $cmd = "call `"$vcvars`" >nul && " + \
        "rc.exe /nologo $vdefs /fo build\defender_tray.res src\defender_tray.rc && " + \
        "cl.exe $cf src\crt_mini.c && " + \
        "cl.exe $cf /GL /DUNICODE /D_UNICODE $vdefs $srcs && " + \
        "link.exe /nologo /LTCG /NODEFAULTLIB /ENTRY:wWinMainCRTStartup " + \
        "/SUBSYSTEM:WINDOWS /OPT:REF /OPT:ICF /DEBUG:NONE /RELEASE " + \
        "/OUT:build\defender-tray.exe $objs $libs"; \
    cmd.exe /c $cmd; \
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }; \
    $sz = (Get-Item build\defender-tray.exe).Length; \
    Write-Output "Built build\defender-tray.exe v$ver ($sz bytes)"

# Verify PE import table stays limited to 5 core OS system DLLs
check-imports:
    $ErrorActionPreference = "Stop"; \
    $vsw = "{{vswhere}}"; \
    $db = & $vsw -latest -products * -requires {{vs_req}} \
        -find "VC\Tools\MSVC\**\Hostx64\x64\dumpbin.exe" | Select-Object -First 1; \
    if (-not $db) { throw "dumpbin.exe not found" }; \
    $deps = (& $db /nologo /dependents build\defender-tray.exe) | \
        Where-Object { $_ -match "^\s+[A-Za-z0-9._-]+\.dll$" } | \
        ForEach-Object { $_.Trim().ToUpperInvariant() } | \
        Sort-Object; \
    $exp = @( \
        "ADVAPI32.DLL", "GDI32.DLL", "KERNEL32.DLL", "SHELL32.DLL", "USER32.DLL" \
    ); \
    Write-Output "PE dependencies: $($deps -join ', ')"; \
    if (Compare-Object $deps $exp) { \
        throw "Unexpected PE dependencies: $($deps -join ', ')" \
    }

# Smoke-test JSON --status output (exit 0), invalid args, and worker pipe guard
smoke:
    $ErrorActionPreference = "Stop"; \
    $exe = "build\defender-tray.exe"; \
    $raw = (& $exe --status | Out-String).Trim(); \
    if ($LASTEXITCODE -ne 0) { throw "--status failed with $LASTEXITCODE" }; \
    $st = $raw | ConvertFrom-Json; \
    if ($st.state -notin @("on", "off", "tamper_locked")) { \
        throw "Invalid state in JSON: $raw" \
    }; \
    if (-not $st.version) { throw "Missing version in JSON: $raw" }; \
    Write-Output "Status JSON: $raw"; \
    $pBad = Start-Process $exe "--unknown-flag" -Wait -PassThru -NoNewWindow; \
    if ($pBad.ExitCode -ne 1) { \
        throw "Expected unknown flag rejection (1), got $($pBad.ExitCode)" \
    }; \
    $pW = Start-Process $exe "--worker" -Wait -PassThru -NoNewWindow; \
    if ($pW.ExitCode -eq 0) { \
        throw "Expected --worker without pipe to fail, got 0" \
    }; \
    $id = [Security.Principal.WindowsIdentity]::GetCurrent(); \
    $isAdmin = ([Security.Principal.WindowsPrincipal]$id).IsInRole( \
        [Security.Principal.WindowsBuiltInRole]::Administrator \
    ); \
    if (-not $isAdmin) { \
        $pDis = Start-Process $exe "--disable" -Wait -PassThru -NoNewWindow; \
        if ($pDis.ExitCode -ne 2) { \
            throw "Expected --disable without admin (2), got $($pDis.ExitCode)" \
        } \
    }

# Package versioned exe and SHA256SUMS.txt into dist/
package version=default_version: (build version)
    $ErrorActionPreference = "Stop"; \
    $ver = "{{version}}".Trim().TrimStart("v"); \
    if (-not (Test-Path dist)) { New-Item -ItemType Directory dist | Out-Null }; \
    $name = "defender-tray-$ver-windows-x64.exe"; \
    $dst = Join-Path dist $name; \
    Copy-Item build\defender-tray.exe $dst -Force; \
    $sha = [System.Security.Cryptography.SHA256]::Create(); \
    $fs = [System.IO.File]::OpenRead((Resolve-Path $dst)); \
    $hex = -join ($sha.ComputeHash($fs) | ForEach-Object { $_.ToString("x2") }); \
    $fs.Close(); $sha.Dispose(); \
    "$hex  $name" | Set-Content -Encoding Ascii dist\SHA256SUMS.txt; \
    Write-Output "$hex  $name"

# Run full verification suite (matches CI)
check: i18n-check fmt-check analyze test build check-imports smoke

# Launch the built tray app
run: build
    Start-Process build\defender-tray.exe

# Remove build and dist artifacts
clean:
    if (Test-Path build) { Remove-Item build -Recurse -Force }
    if (Test-Path dist) { Remove-Item dist -Recurse -Force }
