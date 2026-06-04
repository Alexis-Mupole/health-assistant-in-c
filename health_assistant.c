// ============================================================================
// HealthAssistant v2.5 - Background Health Reminder
// C / Win32 API / SAPI Text-to-Speech
// Subsystem: WINDOWS — no console window (runs in system tray)
// Compile: gcc -Os -s -Wall -Wextra health_assistant.c -luser32 -lkernel32 -lole32 -lshell32 -lcomctl32
// ============================================================================

#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#define INITGUID

#include <windows.h>
#include <ole2.h>
#include <sapi.h>
#include <shellapi.h>
#include <commctrl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _MSC_VER
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "kernel32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "comctl32.lib")
#pragma comment(linker, "/SUBSYSTEM:WINDOWS")
#endif

#define APP_NAME                L"Health Assistant"
#define APP_NAME_SHORT          L"HealthAssistant"
#define APP_VERSION             L"2.5.0"
#define CONFIG_FILE             L"health_assistant.ini"
#define LOG_FILE                L"health_assistant.log"
#define MUTEX_NAME              L"HealthAssistant_SingleInstance"
#define WM_TRAYNOTIFY           (WM_APP + 1)
#define TRAY_ICON_ID            1
#define TIMER_TICK              60000

#define SECTION                 L"Reminders"
#define KEY_POSTURE             L"PostureMinutes"
#define KEY_WATER               L"WaterMinutes"
#define KEY_MEDIC               L"MedicineMinutes"
#define KEY_POSTURE_MSG         L"PostureMessage"
#define KEY_WATER_MSG           L"WaterMessage"
#define KEY_MEDIC_MSG           L"MedicineMessage"
#define KEY_VOICE_RATE          L"VoiceRate"
#define KEY_VOICE_VOLUME        L"VoiceVolume"

#define MB_FLAGS                (MB_OK | MB_SETFOREGROUND | MB_TOPMOST | MB_SYSTEMMODAL)

#define INTERVAL_DEFAULT_POSTURE   20
#define INTERVAL_DEFAULT_WATER     60
#define INTERVAL_DEFAULT_MEDIC     240
#define RESET_AFTER                1440
#define ONE_SECOND                 1000
#define ONE_MINUTE                 60000

#define IDD_SETUP        100
#define IDC_WATER_EDIT   1001
#define IDC_MEDIC_EDIT   1002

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

typedef struct {
    int type;
    int minutes;
    int interval;
    const wchar_t* title;
    UINT icon;
    const wchar_t* tts_default;
} ReminderDef;

static Config g_config;
static ISpVoice* g_pVoice = NULL;
static HANDLE g_hLogMutex = NULL;
static volatile LONG g_bRunning = 1;
static volatile LONG g_bPaused = 0;
static HINSTANCE g_hInst = NULL;
static HWND g_hWnd = NULL;
static int g_minutes_passed = 0;
static int g_reminder_count = 0;

static ReminderDef REMINDERS[] = {
    { 0, 0, INTERVAL_DEFAULT_POSTURE, L"Health Reminder - Posture",
      MB_ICONINFORMATION, L"Sit up straight. Straighten your back." },
    { 1, 0, INTERVAL_DEFAULT_WATER, L"Health Reminder - Hydration",
      MB_ICONINFORMATION, L"Remember to drink water. Stay hydrated." },
    { 2, 0, INTERVAL_DEFAULT_MEDIC, L"Health Reminder - Medicine",
      MB_ICONEXCLAMATION, L"Did you take your medicine? It's important." },
};

static void log_message(const char* level, const wchar_t* message)
{
    if (!g_hLogMutex) return;
    if (WaitForSingleObject(g_hLogMutex, 1000) != WAIT_OBJECT_0) return;

    FILE* log = NULL;
    if (_wfopen_s(&log, LOG_FILE, L"a, ccs=UTF-8") == 0 && log)
    {
        wchar_t timestamp[64];
        SYSTEMTIME st;
        GetLocalTime(&st);
        swprintf_s(timestamp, 64, L"%04d-%02d-%02d %02d:%02d:%02d",
                   st.wYear, st.wMonth, st.wDay,
                   st.wHour, st.wMinute, st.wSecond);

        int msg_len = WideCharToMultiByte(CP_UTF8, 0, message, -1, NULL, 0, NULL, NULL);
        char* msg_utf8 = (char*)malloc(msg_len);
        if (msg_utf8)
        {
            WideCharToMultiByte(CP_UTF8, 0, message, -1, msg_utf8, msg_len, NULL, NULL);
            fprintf(log, "[%S] %s: %s\n", timestamp, level, msg_utf8);
            free(msg_utf8);
        }
        fclose(log);
    }

    ReleaseMutex(g_hLogMutex);
}

static void cleanup(void)
{
    log_message("INFO", L"Cleaning up resources...");

    if (g_hWnd)
    {
        NOTIFYICONDATAW nid;
        memset(&nid, 0, sizeof(nid));
        nid.cbSize = sizeof(NOTIFYICONDATAW);
        nid.hWnd = g_hWnd;
        nid.uID = TRAY_ICON_ID;
        Shell_NotifyIconW(NIM_DELETE, &nid);
    }

    if (g_pVoice)
    {
        ISpVoice_Release(g_pVoice);
        g_pVoice = NULL;
    }
    CoUninitialize();

    if (g_hLogMutex)
    {
        CloseHandle(g_hLogMutex);
        g_hLogMutex = NULL;
    }
}

static void app_exit(void)
{
    InterlockedExchange(&g_bRunning, 0);
    log_message("INFO", L"Shutting down Health Assistant.");
    cleanup();
    ExitProcess(0);
}

static void load_default_config(void)
{
    g_config.posture_minutes = INTERVAL_DEFAULT_POSTURE;
    g_config.water_minutes   = INTERVAL_DEFAULT_WATER;
    g_config.medic_minutes   = INTERVAL_DEFAULT_MEDIC;
    g_config.voice_rate     = 0;
    g_config.voice_volume   = 80;

    wcscpy_s(g_config.msg_posture, 512,
             L"Straighten your back and relax your shoulders. "
             L"Sit up tall, your spine will thank you.");
    wcscpy_s(g_config.msg_water, 512,
             L"Time to drink a glass of water. "
             L"Staying hydrated keeps your energy and focus sharp.");
    wcscpy_s(g_config.msg_medic, 512,
             L"Did you take your medication? "
             L"Following your prescription is essential for your health.");
}

static int read_int_ini(const wchar_t* key, int default_val)
{
    wchar_t buffer[32];
    DWORD ret = GetPrivateProfileStringW(SECTION, key, NULL,
                                         buffer, 32, CONFIG_FILE);
    if (ret == 0 || buffer[0] == L'\0')
        return default_val;
    return _wtoi(buffer);
}

static void read_str_ini(const wchar_t* key, wchar_t* output, int size,
                         const wchar_t* default_val)
{
    DWORD ret = GetPrivateProfileStringW(SECTION, key, default_val,
                                         output, size, CONFIG_FILE);
    if (ret == 0)
        wcscpy_s(output, size, default_val);
}

static int load_config(void)
{
    load_default_config();

    FILE* test = NULL;
    if (_wfopen_s(&test, CONFIG_FILE, L"r") != 0 || !test)
        return -1;
    fclose(test);

    g_config.posture_minutes = read_int_ini(KEY_POSTURE, INTERVAL_DEFAULT_POSTURE);
    g_config.water_minutes   = read_int_ini(KEY_WATER, INTERVAL_DEFAULT_WATER);
    g_config.medic_minutes   = read_int_ini(KEY_MEDIC, INTERVAL_DEFAULT_MEDIC);
    g_config.voice_rate     = read_int_ini(KEY_VOICE_RATE, 0);
    g_config.voice_volume   = read_int_ini(KEY_VOICE_VOLUME, 80);

    read_str_ini(KEY_POSTURE_MSG, g_config.msg_posture, 512,
                 g_config.msg_posture);
    read_str_ini(KEY_WATER_MSG, g_config.msg_water, 512,
                 g_config.msg_water);
    read_str_ini(KEY_MEDIC_MSG, g_config.msg_medic, 512,
                 g_config.msg_medic);

    if (g_config.posture_minutes < 1)  g_config.posture_minutes = INTERVAL_DEFAULT_POSTURE;
    if (g_config.water_minutes < 1)    g_config.water_minutes = INTERVAL_DEFAULT_WATER;
    if (g_config.medic_minutes < 1)    g_config.medic_minutes = INTERVAL_DEFAULT_MEDIC;
    if (g_config.voice_volume < 0)     g_config.voice_volume = 80;
    if (g_config.voice_volume > 100)   g_config.voice_volume = 100;

    log_message("INFO", L"Configuration loaded from INI file");
    return 0;
}

static void save_config(void)
{
    wchar_t buffer[32];

    swprintf_s(buffer, 32, L"%d", g_config.posture_minutes);
    WritePrivateProfileStringW(SECTION, KEY_POSTURE, buffer, CONFIG_FILE);

    swprintf_s(buffer, 32, L"%d", g_config.water_minutes);
    WritePrivateProfileStringW(SECTION, KEY_WATER, buffer, CONFIG_FILE);

    swprintf_s(buffer, 32, L"%d", g_config.medic_minutes);
    WritePrivateProfileStringW(SECTION, KEY_MEDIC, buffer, CONFIG_FILE);

    swprintf_s(buffer, 32, L"%ld", g_config.voice_rate);
    WritePrivateProfileStringW(SECTION, KEY_VOICE_RATE, buffer, CONFIG_FILE);

    swprintf_s(buffer, 32, L"%ld", g_config.voice_volume);
    WritePrivateProfileStringW(SECTION, KEY_VOICE_VOLUME, buffer, CONFIG_FILE);

    WritePrivateProfileStringW(SECTION, KEY_POSTURE_MSG, g_config.msg_posture,
                               CONFIG_FILE);
    WritePrivateProfileStringW(SECTION, KEY_WATER_MSG, g_config.msg_water,
                               CONFIG_FILE);
    WritePrivateProfileStringW(SECTION, KEY_MEDIC_MSG, g_config.msg_medic,
                               CONFIG_FILE);

    log_message("INFO", L"Configuration saved to INI file");
}

static HRESULT init_tts(void)
{
    HRESULT hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (FAILED(hr))
    {
        log_message("ERROR", L"COM initialization failed");
        return hr;
    }

    hr = CoCreateInstance(&CLSID_SpVoice, NULL, CLSCTX_ALL,
                          &IID_ISpVoice, (void**)&g_pVoice);
    if (FAILED(hr))
    {
        log_message("WARNING",
                     L"SAPI not available - silent mode (MessageBox only)");
        CoUninitialize();
        return hr;
    }

    log_message("INFO", L"Speech synthesis initialized successfully");
    return S_OK;
}

static void speak(const wchar_t* text, int is_important)
{
    if (!g_pVoice || !text) return;

    if (g_config.voice_rate != 0)
        ISpVoice_SetRate(g_pVoice, g_config.voice_rate);

    if (g_config.voice_volume > 0 && g_config.voice_volume <= 100)
        ISpVoice_SetVolume(g_pVoice, (USHORT)g_config.voice_volume);

    wchar_t full_text[1024];
    if (is_important)
        swprintf_s(full_text, 1024, L"Attention! %ls", text);
    else
        wcscpy_s(full_text, 1024, text);

    HRESULT hr = ISpVoice_Speak(g_pVoice, full_text,
                                SPF_ASYNC | SPF_PURGEBEFORESPEAK, NULL);
    if (FAILED(hr))
        log_message("ERROR", L"Speech synthesis failed");
}

static void update_tooltip(void)
{
    NOTIFYICONDATAW nid;
    memset(&nid, 0, sizeof(nid));
    nid.cbSize = sizeof(NOTIFYICONDATAW);
    nid.hWnd = g_hWnd;
    nid.uID = TRAY_ICON_ID;
    nid.uFlags = NIF_TIP;

    wchar_t tip[256];
    if (g_bPaused)
        wcscpy_s(tip, 256, L"⏸ Health Assistant - PAUSED");
    else
        swprintf_s(tip, 256,
                   L"Health Assistant - Active\n"
                   L"Posture: %dmin | Water: %dmin | Medicine: %dmin | Reminders: %d",
                   g_config.posture_minutes, g_config.water_minutes,
                   g_config.medic_minutes, g_reminder_count);

    wcscpy_s(nid.szTip, 256, tip);
    Shell_NotifyIconW(NIM_MODIFY, &nid);
}

static void show_reminder(const ReminderDef* reminder)
{
    if (!reminder) return;

    g_reminder_count++;

    const wchar_t* message = NULL;
    switch (reminder->type)
    {
        case 0: message = g_config.msg_posture; break;
        case 1: message = g_config.msg_water;   break;
        case 2: message = g_config.msg_medic;   break;
        default: message = L"Health reminder."; break;
    }

    speak(reminder->tts_default, (reminder->icon == MB_ICONEXCLAMATION));

    MessageBoxW(NULL, message, reminder->title, MB_FLAGS | reminder->icon);

    log_message("REMINDER", reminder->title);
    log_message("DETAIL", message);

    update_tooltip();
}

static void tick_minute(void)
{
    if (g_bPaused) return;

    g_minutes_passed++;

    REMINDERS[0].minutes = g_minutes_passed;
    REMINDERS[1].minutes = g_minutes_passed;
    REMINDERS[2].minutes = g_minutes_passed;

    REMINDERS[0].interval = g_config.posture_minutes;
    REMINDERS[1].interval = g_config.water_minutes;
    REMINDERS[2].interval = g_config.medic_minutes;

    for (int i = 0; i < 3; i++)
    {
        if (REMINDERS[i].minutes % REMINDERS[i].interval == 0)
            show_reminder(&REMINDERS[i]);
    }

    if (g_minutes_passed >= RESET_AFTER)
    {
        log_message("INFO", L"Daily cycle complete. Resetting counter.");
        g_minutes_passed = 0;
    }

    update_tooltip();
}

static void toggle_pause(void)
{
    if (g_bPaused)
    {
        InterlockedExchange(&g_bPaused, 0);
        log_message("INFO", L"Reminders resumed.");
    }
    else
    {
        InterlockedExchange(&g_bPaused, 1);
        log_message("INFO", L"Reminders paused.");
        speak(L"Reminders paused.", 0);
    }

    update_tooltip();
}

static void show_context_menu(void)
{
    HMENU hMenu = CreatePopupMenu();

    if (g_bPaused)
        AppendMenuW(hMenu, MF_STRING, 1001, L"▶ Resume reminders");
    else
        AppendMenuW(hMenu, MF_STRING, 1001, L"⏸ Pause reminders");

    AppendMenuW(hMenu, MF_SEPARATOR, 0, NULL);

    wchar_t info[128];
    swprintf_s(info, 128, L"Today's reminders: %d", g_reminder_count);
    AppendMenuW(hMenu, MF_STRING | MF_GRAYED, 1002, info);

    AppendMenuW(hMenu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(hMenu, MF_STRING, 1003, L"❌ Quit");

    POINT pt;
    GetCursorPos(&pt);
    SetForegroundWindow(g_hWnd);

    TrackPopupMenu(hMenu, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN, pt.x, pt.y, 0, g_hWnd, NULL);

    DestroyMenu(hMenu);
}

static void add_tray_icon(void)
{
    NOTIFYICONDATAW nid;
    memset(&nid, 0, sizeof(nid));
    nid.cbSize = sizeof(NOTIFYICONDATAW);
    nid.hWnd = g_hWnd;
    nid.uID = TRAY_ICON_ID;
    nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    nid.uCallbackMessage = WM_TRAYNOTIFY;
    nid.hIcon = LoadIconW(NULL, (LPCWSTR)IDI_INFORMATION);
    wcscpy_s(nid.szTip, 128, L"Health Assistant - Loading...");

    Shell_NotifyIconW(NIM_ADD, &nid);
    update_tooltip();
}

static LRESULT CALLBACK WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg)
    {
        case WM_CREATE:
            add_tray_icon();
            return 0;

        case WM_TRAYNOTIFY:
            if (lParam == WM_RBUTTONUP || lParam == WM_LBUTTONUP)
                show_context_menu();
            return 0;

        case WM_COMMAND:
            switch (LOWORD(wParam))
            {
                case 1001:
                    toggle_pause();
                    return 0;
                case 1003:
                    app_exit();
            }
            return 0;

        case WM_TIMER:
            if (wParam == 1)
                tick_minute();
            return 0;

        case WM_DESTROY:
            app_exit();
            return 0;

        case WM_ENDSESSION:
            if (wParam == TRUE)
                app_exit();
            return 0;
    }

    return DefWindowProcW(hWnd, msg, wParam, lParam);
}

static INT_PTR CALLBACK SetupDlgProc(HWND hDlg, UINT msg, WPARAM wParam, LPARAM lParam)
{
    UNREFERENCED_PARAMETER(lParam);
    switch (msg)
    {
        case WM_INITDIALOG:
            SetDlgItemInt(hDlg, IDC_WATER_EDIT, g_config.water_minutes, FALSE);
            SetDlgItemInt(hDlg, IDC_MEDIC_EDIT, g_config.medic_minutes, FALSE);
            return TRUE;

        case WM_COMMAND:
            switch (LOWORD(wParam))
            {
                case IDOK:
                {
                    BOOL ok;
                    UINT val = GetDlgItemInt(hDlg, IDC_WATER_EDIT, &ok, FALSE);
                    if (ok && val >= 1 && val <= 1440)
                        g_config.water_minutes = val;

                    val = GetDlgItemInt(hDlg, IDC_MEDIC_EDIT, &ok, FALSE);
                    if (ok && val >= 1 && val <= 1440)
                        g_config.medic_minutes = val;

                    EndDialog(hDlg, IDOK);
                    return TRUE;
                }
                case IDCANCEL:
                    EndDialog(hDlg, IDCANCEL);
                    return TRUE;
            }
            break;
    }
    return FALSE;
}

static int first_run_setup(void)
{
    load_default_config();

    INT_PTR result = DialogBoxParamW(g_hInst, MAKEINTRESOURCEW(IDD_SETUP),
                                      NULL, SetupDlgProc, 0);

    if (result == IDOK)
        log_message("INFO", L"User configured intervals via setup dialog");
    else
        log_message("INFO", L"Setup dialog cancelled — using default intervals");

    save_config();

    log_message("INFO", L"Initial configuration created");
    return 0;
}

static void show_startup_banner(void)
{
    wchar_t config_path[MAX_PATH];
    GetCurrentDirectoryW(MAX_PATH, config_path);

    wchar_t log_msg[1024];
    swprintf_s(log_msg, 1024,
               L"╔══════════════════════════════════════════════╗\n"
               L"║  %ls v%ls                              ║\n"
               L"║  Config : %ls\\%ls            ║\n"
               L"║  Logs   : %ls\\%ls               ║\n"
               L"╚══════════════════════════════════════════════╝\n"
               L"Intervals: Posture=%dmin | Water=%dmin | Medicine=%dmin\n"
               L"Speech synthesis: %ls\n"
               L"PID: %lu\n",
               APP_NAME, APP_VERSION,
               config_path, CONFIG_FILE,
               config_path, LOG_FILE,
               g_config.posture_minutes,
               g_config.water_minutes,
               g_config.medic_minutes,
               g_pVoice ? L"ACTIVE" : L"UNAVAILABLE",
               GetCurrentProcessId());

    log_message("INFO", log_msg);

    update_tooltip();
}

static void dbg(const wchar_t* msg)
{
    OutputDebugStringW(msg);
    log_message("DEBUG", msg);
}

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpCmdLine, int nCmdShow)
{
    UNREFERENCED_PARAMETER(hPrevInstance);
    UNREFERENCED_PARAMETER(lpCmdLine);
    UNREFERENCED_PARAMETER(nCmdShow);

    g_hInst = hInstance;

    BOOL bSetupMode = FALSE;
    if (lpCmdLine && *lpCmdLine && strstr(lpCmdLine, "--setup") != NULL)
        bSetupMode = TRUE;

    if (bSetupMode)
    {
        g_hLogMutex = CreateMutexW(NULL, FALSE, MUTEX_NAME);
        load_config();
        DialogBoxParamW(g_hInst, MAKEINTRESOURCEW(IDD_SETUP), NULL, SetupDlgProc, 0);
        save_config();
        if (g_hLogMutex) CloseHandle(g_hLogMutex);
        return 0;
    }

    g_hLogMutex = CreateMutexW(NULL, FALSE, MUTEX_NAME);
    if (!g_hLogMutex)
    {
        MessageBoxW(NULL,
                     L"Could not create the log mutex.\n"
                     L"System error: check your permissions.",
                     APP_NAME, MB_OK | MB_ICONERROR);
        return 1;
    }

    if (GetLastError() == ERROR_ALREADY_EXISTS)
    {
        MessageBoxW(NULL,
                     L"Health Assistant is already running.\n"
                     L"Check your system tray (notification area).",
                     APP_NAME, MB_OK | MB_ICONWARNING | MB_SETFOREGROUND | MB_TOPMOST);
        CloseHandle(g_hLogMutex);
        return 0;
    }

    dbg(L"Starting Health Assistant v2.5\n");
    log_message("INFO", L"╔════════════════════════════════════════╗");
    log_message("INFO", L"║  Starting Health Assistant v2.5       ║");
    log_message("INFO", L"╚════════════════════════════════════════╝");

    if (load_config() != 0)
    {
        dbg(L"First launch - creating configuration\n");
        first_run_setup();
    }
    else
    {
        dbg(L"Configuration loaded successfully\n");
    }

    HRESULT hr_tts = init_tts();
    if (SUCCEEDED(hr_tts))
        dbg(L"SAPI initialized successfully\n");
    else
        dbg(L"SAPI unavailable - MessageBox only mode\n");

    INITCOMMONCONTROLSEX icex = { sizeof(INITCOMMONCONTROLSEX), ICC_STANDARD_CLASSES };
    if (!InitCommonControlsEx(&icex))
        dbg(L"InitCommonControlsEx failed (non-fatal)\n");

    WNDCLASSW wc = { 0 };
    wc.lpfnWndProc   = WndProc;
    wc.hInstance     = g_hInst;
    wc.lpszClassName = APP_NAME_SHORT;
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.hCursor       = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);

    if (!RegisterClassW(&wc))
    {
        wchar_t err[256];
        swprintf_s(err, 256, L"RegisterClassW failed. Error: %lu", GetLastError());
        MessageBoxW(NULL, err, APP_NAME, MB_OK | MB_ICONERROR);
        log_message("ERROR", err);
        dbg(err); dbg(L"\n");
        cleanup();
        return 1;
    }
    dbg(L"Window class registered\n");

    g_hWnd = CreateWindowExW(0, APP_NAME_SHORT, APP_NAME,
                             0, 0, 0, 0, 0,
                             HWND_MESSAGE, NULL, g_hInst, NULL);

    if (!g_hWnd)
    {
        wchar_t err[256];
        swprintf_s(err, 256, L"CreateWindowExW failed. Error: %lu", GetLastError());
        MessageBoxW(NULL, err, APP_NAME, MB_OK | MB_ICONERROR);
        log_message("ERROR", err);
        dbg(err); dbg(L"\n");
        cleanup();
        return 1;
    }
    dbg(L"Message-only window created\n");

    show_startup_banner();

    speak(L"Health Assistant is now active. I will look after you.", 0);

    wchar_t startup_msg[512];
    swprintf_s(startup_msg, 512,
               L"Health Assistant is running in the background.\n\n"
               L"Configured reminders:\n"
               L"  • Posture     : every %d min\n"
               L"  • Hydration   : every %d min\n"
               L"  • Medicine    : every %d min\n\n"
               L"✓ Quick access: system tray icon\n"
               L"✓ Voice output: %ls\n"
               L"✓ Logging: enabled\n\n"
               L"Right-click the tray icon to pause / quit.",
               g_config.posture_minutes,
               g_config.water_minutes,
               g_config.medic_minutes,
               g_pVoice ? L"ACTIVE" : L"UNAVAILABLE (SAPI not found)");

    MessageBoxW(NULL, startup_msg, APP_NAME,
                MB_OK | MB_ICONINFORMATION | MB_SETFOREGROUND | MB_TOPMOST);

    SetTimer(g_hWnd, 1, TIMER_TICK, NULL);

    log_message("INFO",
                L"Message loop started. Application is running in the background.");

    MSG msg;
    while (g_bRunning && GetMessageW(&msg, NULL, 0, 0) > 0)
    {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    cleanup();
    return 0;
}
