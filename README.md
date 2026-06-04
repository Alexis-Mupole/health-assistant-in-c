# Health Assistant

A lightweight background health reminder for Windows with text-to-speech (TTS).

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](LICENSE)
![Platform](https://img.shields.io/badge/platform-Windows%207+-blue)
![Size](https://img.shields.io/badge/size-40%20KB-brightgreen)

Sits in your system tray and reminds you — by voice and popup — to maintain good posture, drink water, and take medications throughout the day.

## Features

- **3 configurable reminders** — posture, hydration, medicine
- **Text-to-speech** via Microsoft SAPI (English voice)
- **System tray** icon with context menu (Pause / Resume, Quit, reminder count)
- **Customizable intervals and messages** via INI file — no recompilation needed
- **Setup dialog** on first launch to configure water & medicine intervals
- **Graceful degradation** — works without SAPI (MessageBox only)
- **Single instance** — prevents duplicate processes
- **Clean shutdown** — handles logoff and shutdown events
- **No console window** — runs silently in the background
- **~40 KB** standalone executable, zero external dependencies

## Requirements

- **Windows 7 or later** (x64)
- **Microsoft SAPI** — pre-installed on all modern Windows versions
- **Compiler (optional)** — MinGW-w64 (gcc) or MSVC if building from source

## Download

Grab the latest `health_assistant.exe` from the [Releases](https://github.com/username/health-assistant/releases) page. No installation needed — just run it.

## Quick Start

```batch
health_assistant.exe
```

On first launch, a setup dialog asks for your preferred reminder intervals. After that, the app minimizes to the system tray.

Right-click the tray icon to:
- **Pause / Resume** reminders
- See today's **reminder count**
- **Quit** the application

### Re-run the setup dialog

```batch
health_assistant.exe --setup
```

## Configuration

All settings are in `health_assistant.ini` (created automatically on first run).

```ini
[Reminders]
PostureMinutes=20
WaterMinutes=60
MedicineMinutes=240
PostureMessage=Sit up straight. Straighten your back.
WaterMessage=Remember to drink water. Stay hydrated.
MedicineMessage=Did you take your medicine? It's important.
VoiceRate=0
VoiceVolume=80
```

Edit the file with Notepad while the app is stopped, then restart.

## Default Intervals

| Reminder  | Default | Range      |
|-----------|---------|------------|
| Posture   | 20 min  | 1 - 480    |
| Water     | 60 min  | 1 - 1440   |
| Medicine  | 240 min | 1 - 1440   |

## Building from Source

### Prerequisites

- **MinGW-w64** (gcc) 8+ or **MSVC** (Visual Studio 2019+)
- Git (optional)

### MinGW-w64

```batch
windres health_assistant.rc -O coff -o health_assistant_res.o
gcc -Os -s -Wall -Wextra -o health_assistant.exe health_assistant.c health_assistant_res.o -luser32 -lkernel32 -lole32 -lshell32 -lcomctl32
```

### Make

```batch
make
```

### MSVC

```batch
rc health_assistant.rc
cl /O1 /W4 /Fehealth_assistant.exe health_assistant.c health_assistant.res user32.lib kernel32.lib ole32.lib shell32.lib comctl32.lib
```

## Project Structure

```
health-assistant/
├── health_assistant.c      # Main source (Win32 API + SAPI)
├── health_assistant.rc     # Dialog resource (setup wizard)
├── Makefile                # Build automation (MinGW)
├── LICENSE
├── README.md
├── CONTRIBUTING.md
├── TECHNICAL_DOCS.md
└── health_assistant.exe    # Pre-built binary
```

## License

[MIT](LICENSE)
