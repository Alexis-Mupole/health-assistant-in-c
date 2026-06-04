# Technical Documentation

**Health Assistant v2.5** — C / Win32 API / SAPI Text-to-Speech

---

## Table of Contents

1. [Overview](#1-overview)
2. [Architecture](#2-architecture)
3. [Startup Sequence](#3-startup-sequence)
4. [Reminder Engine](#4-reminder-engine)
5. [Text-to-Speech (SAPI)](#5-text-to-speech-sapi)
6. [System Tray & Context Menu](#6-system-tray--context-menu)
7. [Setup Dialog](#7-setup-dialog)
8. [Configuration System](#8-configuration-system)
9. [Logging](#9-logging)
10. [Error Handling & Robustness](#10-error-handling--robustness)
11. [Build & Deploy](#11-build--deploy)
12. [Process Lifecycle](#12-process-lifecycle)

---

## 1. Overview

**Health Assistant** is a background service for Windows written in **C** using the **Win32 API** and **Microsoft SAPI** for text-to-speech. It reminds the user at configurable intervals to maintain good posture, drink water, and take medication.

### Key Design Decisions

| Decision | Rationale |
|----------|-----------|
| `WinMain` entry point + `/SUBSYSTEM:WINDOWS` | No console window flash |
| Message-only window (`HWND_MESSAGE`) | Pure message dispatch, no visual presence |
| `SetTimer` (60s) instead of `Sleep()` | Integrates with Windows message loop, responsive shutdown |
| System tray icon | Background presence with user control |
| INI file for configuration | Simple, editable with Notepad, no recompilation needed |
| Single-instance mutex | Prevents duplicate processes |
| Dialog resource (`.rc`) | Standard Windows setup UI without extra dependencies |

---

## 2. Architecture

```
┌─────────────────────────────────────────────────────────┐
│                  HealthAssistant.exe                      │
├─────────────────────────────────────────────────────────┤
│  ┌──────────────────────┐   ┌────────────────────────┐  │
│  │  WinMain              │   │  WndProc (message loop) │  │
│  │  ├─ Mutex check       │   │  ├─ WM_CREATE          │  │
│  │  ├─ Config load       │   │  ├─ WM_TRAYNOTIFY      │  │
│  │  ├─ SAPI init         │   │  ├─ WM_TIMER → tick()  │  │
│  │  ├─ Window creation   │   │  ├─ WM_COMMAND         │  │
│  │  └─ Message loop      │   │  └─ WM_ENDSESSION      │  │
│  └──────────────────────┘   └────────────────────────┘  │
│           │                          │                   │
│           ▼                          ▼                   │
│  ┌──────────────────────┐   ┌────────────────────────┐  │
│  │  Config (INI)         │   │  System Tray            │  │
│  │  ├─ Load / Save       │   │  ├─ Shell_NotifyIconW  │  │
│  │  └─ Defaults          │   │  └─ Context menu       │  │
│  └──────────────────────┘   └────────────────────────┘  │
│           │                          │                   │
│           ▼                          ▼                   │
│  ┌──────────────────────┐   ┌────────────────────────┐  │
│  │  SAPI TTS             │   │  MessageBox             │  │
│  │  ├─ CoCreateInstance  │   │  (visual notification)  │  │
│  │  └─ ISpVoice::Speak() │   │                         │  │
│  └──────────────────────┘   └────────────────────────┘  │
│                                                           │
│  ┌──────────────────────────────────────────────────┐     │
│  │  Logging (health_assistant.log)                   │     │
│  └──────────────────────────────────────────────────┘     │
└─────────────────────────────────────────────────────────┘
```

### Source Files

| File | Purpose |
|------|---------|
| `health_assistant.c` | Main application (718 lines) |
| `health_assistant.rc` | Dialog resource for setup wizard |
| `health_assistant.ini` | User configuration (auto-created) |
| `health_assistant.log` | Event log (auto-created) |
| `Makefile` | Build automation for MinGW-w64 |

---

## 3. Startup Sequence

```
WinMain()
  │
  ├─ Parse command line (--setup flag)
  │
  ├─ Create log mutex
  │
  ├─ Single-instance check (CreateMutexW + ERROR_ALREADY_EXISTS)
  │
  ├─ load_config() → load_default_config() if INI missing → first_run_setup()
  │     │
  │     └─ first_run_setup(): DialogBoxParamW → save_config()
  │
  ├─ init_tts(): CoInitializeEx + CoCreateInstance(CLSID_SpVoice)
  │
  ├─ InitCommonControlsEx
  │
  ├─ RegisterClassW (WNDCLASSW for message-only window)
  │
  ├─ CreateWindowExW (HWND_MESSAGE, no style)
  │     │
  │     └─ WM_CREATE → add_tray_icon()
  │
  ├─ show_startup_banner() (log only)
  ├─ speak() welcome message
  ├─ MessageBoxW startup info
  ├─ SetTimer(hWnd, 1, 60000, NULL)
  │
  └─ Message loop (GetMessageW / DispatchMessageW)
```

### Special modes

- **First run** (`load_config()` returns -1): The setup dialog is shown with default values. On OK/Cancel, defaults are saved to INI.
- **`--setup` flag**: Loads existing config, shows dialog, saves changes, exits. Skips mutex, SAPI, window creation entirely.

---

## 4. Reminder Engine

### Timer-based tick

The reminder engine runs on a 60-second Windows timer (`WM_TIMER`):

```c
case WM_TIMER:
    if (wParam == 1)
        tick_minute();
    return 0;
```

### tick_minute() logic

```c
static void tick_minute(void)
{
    if (g_bPaused) return;

    g_minutes_passed++;

    // Update each reminder's current minute and interval
    REMINDERS[0].interval = g_config.posture_minutes;
    REMINDERS[1].interval = g_config.water_minutes;
    REMINDERS[2].interval = g_config.medic_minutes;

    for (int i = 0; i < 3; i++)
    {
        if (REMINDERS[i].minutes % REMINDERS[i].interval == 0)
            show_reminder(&REMINDERS[i]);
    }

    // Daily counter reset
    if (g_minutes_passed >= RESET_AFTER)  // 1440 = 24h
        g_minutes_passed = 0;
}
```

### Reminder notification (show_reminder)

1. **Increment** `g_reminder_count`
2. **Speak** the reminder TTS message (asynchronous, non-blocking)
3. **Show** a modal `MessageBoxW` (blocking)
4. **Log** the event
5. **Update** tray tooltip

### Pause/Resume

An atomic flag (`LONG g_bPaused`) controls the reminder engine. The context menu item toggles it via `InterlockedExchange`.

---

## 5. Text-to-Speech (SAPI)

### Initialization

```c
static HRESULT init_tts(void)
{
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    CoCreateInstance(&CLSID_SpVoice, NULL, CLSCTX_ALL,
                     &IID_ISpVoice, (void**)&g_pVoice);
}
```

- Uses **MTA** (Multi-Threaded Apartment) — sufficient for a single-threaded app
- If SAPI is unavailable (Windows Nano, Server Core), the app continues silently with MessageBox-only notifications

### Speech function

```c
static void speak(const wchar_t* text, int is_important)
{
    ISpVoice_SetRate(g_pVoice, g_config.voice_rate);
    ISpVoice_SetVolume(g_pVoice, (USHORT)g_config.voice_volume);

    // Prefix important messages (medicine) with "Attention!"
    ISpVoice_Speak(g_pVoice, full_text,
                   SPF_ASYNC | SPF_PURGEBEFORESPEAK, NULL);
}
```

| Flag | Effect |
|------|--------|
| `SPF_ASYNC` | Non-blocking — returns immediately |
| `SPF_PURGEBEFORESPEAK` | Cancels any currently speaking phrase |

### Graceful degradation

If `CoCreateInstance` fails (SAPI not installed):
- `g_pVoice` remains NULL
- `speak()` returns immediately without speaking
- A warning is logged
- The app continues with MessageBox-only notifications

---

## 6. System Tray & Context Menu

### Tray Icon

Added in `WM_CREATE` using `NOTIFYICONDATAW`:

```c
nid.cbSize = sizeof(NOTIFYICONDATAW);
nid.hWnd = g_hWnd;
nid.uID = TRAY_ICON_ID;       // 1
nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
nid.uCallbackMessage = WM_TRAYNOTIFY;  // WM_APP + 1
nid.hIcon = LoadIconW(NULL, IDI_INFORMATION);
```

uses the system `IDI_INFORMATION` icon (always available, no external resource file needed).

### Context Menu (show_context_menu)

Right-click on the tray icon triggers:

```
▶ Resume reminders      (or ⏸ Pause reminders)
─────────────────────────
  Today's reminders: N   (grayed out)
─────────────────────────
❌ Quit
```

### Tooltip

Dynamically updated via `NIM_MODIFY`:

```
Health Assistant - Active
Posture: 20min | Water: 60min | Medicine: 240min | Reminders: 5
```

When paused: `⏸ Health Assistant - PAUSED`

### Restoring the icon after Explorer restart

Not yet implemented. Future improvement: listen for `TaskbarCreated` registered message and re-add the icon.

---

## 7. Setup Dialog

### Resource definition (health_assistant.rc)

A standard `DIALOGEX` resource with 9 controls:

```
IDD_SETUP DIALOGEX 0, 0, 280, 145
CAPTION "Health Assistant - Setup"
FONT 9, "Segoe UI"
```

Controls:
- 2 static text labels
- 2 edit controls (ES_NUMBER) for water / medicine intervals
- 2 static text lines about posture
- OK and Cancel push buttons

### Dialog procedure (SetupDlgProc)

```c
WM_INITDIALOG → SetDlgItemInt() to pre-fill current values
WM_COMMAND:
  IDOK     → Read values via GetDlgItemInt(), validate (1-1440), EndDialog
  IDCANCEL → EndDialog (values unchanged)
```

### Integration

- **First run**: Called from `first_run_setup()` after loading defaults
- **Reconfiguration**: Called from `WinMain` when `--setup` flag is passed
- Always followed by `save_config()` to persist any changes

---

## 8. Configuration System

### Format

Standard Windows INI file using `GetPrivateProfileStringW` / `WritePrivateProfileStringW`.

### Section: `[Reminders]`

| Key | Type | Default | Range |
|-----|------|---------|-------|
| `PostureMinutes` | int | 20 | 1-480 |
| `WaterMinutes` | int | 60 | 1-1440 |
| `MedicineMinutes` | int | 240 | 1-1440 |
| `PostureMessage` | string | "Sit up straight..." | — |
| `WaterMessage` | string | "Remember to drink..." | — |
| `MedicineMessage` | string | "Did you take..." | — |
| `VoiceRate` | long | 0 | -10 to 10 |
| `VoiceVolume` | long | 80 | 0 to 100 |

### Config structure

```c
typedef struct {
    int posture_minutes;
    int water_minutes;
    int medic_minutes;
    wchar_t msg_posture[512];
    wchar_t msg_water[512];
    wchar_t msg_medic[512];
    long voice_rate;
    long voice_volume;
} Config;
```

### First run detection

`load_config()` attempts to open the INI file. If it fails, returns -1, triggering `first_run_setup()` which:
1. Loads hardcoded defaults
2. Shows the setup dialog
3. Saves the configuration

---

## 9. Logging

### Format

```
[2026-06-04 10:00:00] LEVEL: message
```

### Levels

| Level | Usage |
|-------|-------|
| `INFO` | Startup, config loading, state changes |
| `REMINDER` | A reminder was triggered |
| `DETAIL` | The specific reminder message |
| `WARNING` | SAPI unavailable, non-fatal errors |
| `ERROR` | Critical failures (window creation, etc.) |
| `DEBUG` | Diagnostic messages (OutputDebugStringW) |

### Implementation

- Thread-safe via `g_hLogMutex` (prepared for future multi-threading)
- UTF-8 encoding for international character support
- File opened/closed for each write (no handle leaks)
- File is not locked — can be read with `tail -f` or Notepad while app runs

---

## 10. Error Handling & Robustness

### Defensive patterns

| Scenario | Handling |
|----------|----------|
| SAPI unavailable | Graceful degradation — MessageBox only |
| RegisterClassW fails | MessageBox error, cleanup, exit |
| CreateWindowExW fails | MessageBox error, cleanup, exit |
| Mutex creation fails | Log returns early (no crash) |
| Invalid INI values | Clamped to valid range or defaults restored |
| Logoff / shutdown | `WM_ENDSESSION` handler → clean shutdown |

### Resource cleanup

All resources are released in `cleanup()`:
- `Shell_NotifyIconW(NIM_DELETE)` — removes tray icon
- `ISpVoice_Release()` — releases COM object
- `CoUninitialize()` — shuts down COM
- `CloseHandle()` — closes log mutex

### Memory safety

- No dynamic allocation after startup
- All buffers are stack-allocated with explicit sizes
- String functions use `swprintf_s` / `wcscpy_s` (bounds-checked)
- COM object is null-checked before each use

---

## 11. Build & Deploy

### MinGW-w64

```batch
windres health_assistant.rc -O coff -o health_assistant_res.o
gcc -Os -s -Wall -Wextra -o health_assistant.exe ^
    health_assistant.c health_assistant_res.o ^
    -luser32 -lkernel32 -lole32 -lshell32 -lcomctl32
```

### MSVC

```batch
rc health_assistant.rc
cl /O1 /W4 /Fehealth_assistant.exe health_assistant.c ^
    health_assistant.res user32.lib kernel32.lib ^
    ole32.lib shell32.lib comctl32.lib
```

### Binary characteristics

| Property | Value |
|----------|-------|
| Subsystem | `WINDOWS` (no console) |
| Entry point | `WinMain` |
| Size (MinGW -Os -s) | ~40 KB |
| Size (MSVC /O1) | ~35 KB |
| CPU usage | 0% (idle) |
| RAM usage | ~1.2 MB |
| Dependencies | `kernel32.dll`, `user32.dll`, `ole32.dll`, `shell32.dll`, `comctl32.dll` |

### Deployment

```
health-assistant/
├── health_assistant.exe
├── health_assistant.ini      (auto-created)
├── health_assistant.log      (auto-created)
├── health_assistant.c
├── health_assistant.rc
├── Makefile
├── LICENSE
├── README.md
├── CONTRIBUTING.md
└── TECHNICAL_DOCS.md
```

Portable: copy `health_assistant.exe` anywhere on Windows 7+. No installation required.

---

## 12. Process Lifecycle

### State machine

```
  START
    │
    ▼
  INIT ──→ SETUP_DIALOG (first run only)
    │
    ▼
  RUNNING ──→ TRAY_ICON_ACTIVE
    │
    ├── Timer tick → EVALUATE_REMINDERS
    │                  ├── SPEAK (async)
    │                  └── MESSAGEBOX (blocking)
    │
    ├── Pause → PAUSED (timer ticks ignored)
    │
    └── WM_ENDSESSION → CLEANUP → EXIT
```

### Shutdown methods

| Method | Clean? | Mechanism |
|--------|--------|-----------|
| Quit from tray menu | ✅ | `app_exit()` → `cleanup()` → `ExitProcess()` |
| Windows logoff/shutdown | ✅ | `WM_ENDSESSION` → `app_exit()` |
| Task Manager | ❌ | `TerminateProcess()` (brutal) |
| `taskkill /F` | ❌ | `TerminateProcess()` (brutal) |

### Auto-start at login

```batch
:: Via Startup folder
copy health_assistant.exe "%APPDATA%\Microsoft\Windows\Start Menu\Programs\Startup\"

:: Via scheduled task (recommended)
schtasks /Create /SC ONLOGON /TN "HealthAssistant" /TR "C:\path\to\health_assistant.exe" /DELAY 0000:01
```

---

## References

| API | Module | Purpose |
|-----|--------|---------|
| `WinMain` | `kernel32.dll` | Application entry point |
| `CreateMutexW` | `kernel32.dll` | Single-instance guard |
| `RegisterClassW` | `user32.dll` | Window class registration |
| `CreateWindowExW` | `user32.dll` | Message-only window creation |
| `SetTimer` | `user32.dll` | 60-second tick timer |
| `MessageBoxW` | `user32.dll` | Visual notification |
| `Shell_NotifyIconW` | `shell32.dll` | System tray icon |
| `DialogBoxParamW` | `user32.dll` | Setup dialog |
| `GetPrivateProfileStringW` | `kernel32.dll` | INI file reading |
| `WritePrivateProfileStringW` | `kernel32.dll` | INI file writing |
| `CoInitializeEx` | `ole32.dll` | COM initialization |
| `CoCreateInstance` | `ole32.dll` | SAPI voice object creation |
| `ISpVoice::Speak` | `sapi.dll` | Text-to-speech |
