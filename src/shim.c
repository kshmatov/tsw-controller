/* Замена PieHid64.dll: игра видит один RailDriver, данные которого
 * берутся с обычных джойстиков по настройкам из PieHid64.ini.
 * Сигнатуры повторяют PieHid64.h из PI Engineering SDK, ординалы —
 * оригинальную DLL (игра импортирует функции по ординалам). */
#include <windows.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "joy.h"
#include "mapper.h"

#define PI_VID          0x5F3
#define RAILDRIVER_PID  0xD2
#define READ_LENGTH     RD_REPORT_LEN
/* TrainSimWorld.exe принимает устройство только при GetWriteLength() == 9 */
#define WRITE_LENGTH    9
#define CALLBACK_BUF    80

#define ERR_NONE        0
#define ERR_NO_DEVICES  102
#define ERR_BAD_HANDLE  301

/* Раскладка без SerialNumberString: оригинальная DLL игры собрана из
 * версии SDK до v2001. Заполняется только первая запись массива. */
typedef struct {
    DWORD PID;
    DWORD Usage;
    DWORD UP;
    LONG readSize;
    LONG writeSize;
    char DevicePath[256];
    DWORD Handle;
    DWORD Version;
    char ManufacturerString[128];
    char ProductString[128];
} TEnumHIDInfo;

typedef DWORD(__stdcall *PHIDDataEvent)(UCHAR *pData, DWORD deviceID, DWORD error);
typedef DWORD(__stdcall *PHIDErrorEvent)(DWORD deviceID, DWORD status);

static HMODULE g_module;
static CRITICAL_SECTION g_lock;
static HANDLE g_thread, g_stop;
static DWORD g_thread_id;
static PHIDDataEvent volatile g_data_cb;
static PHIDErrorEvent volatile g_error_cb;
static volatile LONG g_disabled, g_suppress;

/* защищены g_lock */
static unsigned char g_report[RD_REPORT_LEN];
static rd_config g_cfg;
static rd_state g_state;

static char g_ini_path[MAX_PATH], g_log_path[MAX_PATH];
static FILETIME g_ini_mtime;

static void log_msg(const char *fmt, ...)
{
    if (!g_cfg.log || !g_log_path[0])
        return;
    FILE *f = fopen(g_log_path, "a");
    if (!f)
        return;
    SYSTEMTIME t;
    GetLocalTime(&t);
    fprintf(f, "%02d:%02d:%02d.%03d ", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
    va_list ap;
    va_start(ap, fmt);
    vfprintf(f, fmt, ap);
    va_end(ap);
    fputc('\n', f);
    fclose(f);
}

static void init_paths(void)
{
    char dir[MAX_PATH];
    DWORD n = GetModuleFileNameA(g_module, dir, sizeof dir);
    if (!n || n >= sizeof dir)
        return;
    char *slash = strrchr(dir, '\\');
    if (slash)
        slash[1] = '\0';
    snprintf(g_ini_path, sizeof g_ini_path, "%sPieHid64.ini", dir);
    snprintf(g_log_path, sizeof g_log_path, "%sPieHid64.log", dir);
}

static int ini_mtime(FILETIME *ft)
{
    WIN32_FILE_ATTRIBUTE_DATA a;
    if (!GetFileAttributesExA(g_ini_path, GetFileExInfoStandard, &a))
        return 0;
    *ft = a.ftLastWriteTime;
    return 1;
}

/* Перечитывает конфигурацию; вызывать под g_lock. */
static void load_config(void)
{
    rd_config cfg;
    rd_config_defaults(&cfg);

    HANDLE h = CreateFileA(g_ini_path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                           OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        g_cfg = cfg;
        rd_state_reset(&g_state, &g_cfg);
        log_msg("нет файла настроек %s, все оси в значениях по умолчанию", g_ini_path);
        return;
    }
    DWORD size = GetFileSize(h, NULL), got = 0;
    char *text = (size != INVALID_FILE_SIZE && size < (1u << 20)) ? HeapAlloc(GetProcessHeap(), 0, size + 1) : NULL;
    if (text && ReadFile(h, text, size, &got, NULL)) {
        text[got] = '\0';
        char err[2048];
        int nerr = rd_config_parse(&cfg, text, err, sizeof err);
        g_cfg = cfg;
        if (nerr)
            log_msg("в %s найдено ошибок: %d\n%s", g_ini_path, nerr, err);
        else
            log_msg("настройки загружены из %s", g_ini_path);
    } else {
        g_cfg = cfg;
        log_msg("не удалось прочитать %s", g_ini_path);
    }
    if (text)
        HeapFree(GetProcessHeap(), 0, text);
    CloseHandle(h);
    rd_state_reset(&g_state, &g_cfg);
}

static DWORD WINAPI poll_thread(LPVOID arg)
{
    (void)arg;
    joy_dev *devs[MAX_JOYS] = { 0 };
    DWORD last_open = GetTickCount() - 10000, last_ini_check = GetTickCount();
    unsigned char last_sent[RD_REPORT_LEN];
    int sent_once = 0;

    for (;;) {
        EnterCriticalSection(&g_lock);
        DWORD now = GetTickCount();

        if (now - last_ini_check >= 1000) {
            FILETIME ft;
            last_ini_check = now;
            if (ini_mtime(&ft) && CompareFileTime(&ft, &g_ini_mtime) != 0) {
                g_ini_mtime = ft;
                load_config();
                /* слоты могли поменяться — открываем устройства заново */
                for (int i = 0; i < MAX_JOYS; i++) {
                    joy_close(devs[i]);
                    devs[i] = NULL;
                }
                last_open = now - 10000;
            }
        }

        /* джойстик может быть подключён после запуска игры */
        if (now - last_open >= 2000) {
            last_open = now;
            for (int i = 0; i < MAX_JOYS; i++)
                if (g_cfg.joy[i].used && !devs[i] && (devs[i] = joy_open(&g_cfg.joy[i])))
                    log_msg("джойстик в слоте %d подключён", i);
        }

        joy_state js[MAX_JOYS];
        memset(js, 0, sizeof js);
        for (int i = 0; i < MAX_JOYS; i++) {
            js[i].pov = -1;
            if (devs[i] && !joy_poll(devs[i], &js[i])) {
                log_msg("джойстик в слоте %d отключён", i);
                joy_close(devs[i]);
                devs[i] = NULL;
                memset(&js[i], 0, sizeof js[i]);
                js[i].pov = -1;
            }
        }

        rd_build_report(&g_cfg, &g_state, js, g_report);
        unsigned char buf[CALLBACK_BUF] = { 0 };
        memcpy(buf, g_report, RD_REPORT_LEN);
        int poll_ms = 1000 / g_cfg.poll_hz;
        LeaveCriticalSection(&g_lock);

        PHIDDataEvent cb = g_data_cb;
        int changed = !sent_once || memcmp(buf, last_sent, RD_REPORT_LEN) != 0;
        if (cb && !g_disabled && (changed || !g_suppress)) {
            memcpy(last_sent, buf, RD_REPORT_LEN);
            sent_once = 1;
            cb(buf, 0, 0);
        }

        if (WaitForSingleObject(g_stop, (DWORD)poll_ms) == WAIT_OBJECT_0)
            break;
    }
    for (int i = 0; i < MAX_JOYS; i++)
        joy_close(devs[i]);
    return 0;
}

static void start_thread(void)
{
    if (g_thread)
        return;
    ResetEvent(g_stop);
    g_thread = CreateThread(NULL, 0, poll_thread, NULL, 0, &g_thread_id);
    log_msg(g_thread ? "опрос джойстиков запущен" : "не удалось создать поток опроса");
}

static void stop_thread(void)
{
    if (!g_thread)
        return;
    SetEvent(g_stop);
    if (GetCurrentThreadId() != g_thread_id)
        WaitForSingleObject(g_thread, 2000);
    CloseHandle(g_thread);
    g_thread = NULL;
    log_msg("опрос джойстиков остановлен");
}

static void copy_report(UCHAR *data)
{
    EnterCriticalSection(&g_lock);
    memcpy(data, g_report, RD_REPORT_LEN);
    LeaveCriticalSection(&g_lock);
}

__declspec(dllexport) DWORD __stdcall EnumeratePIE(LONG VID, TEnumHIDInfo *info, LONG *count)
{
    log_msg("EnumeratePIE(VID=0x%lX)", (unsigned long)VID);
    if (!info || !count)
        return ERR_NO_DEVICES;
    if (VID != PI_VID) {
        *count = 0;
        return ERR_NONE;
    }
    TEnumHIDInfo *d = &info[0];
    memset(d, 0, sizeof *d);
    d->PID = RAILDRIVER_PID;
    d->Usage = 1;
    d->UP = 0xC;
    d->readSize = READ_LENGTH;
    d->writeSize = WRITE_LENGTH;
    lstrcpynA(d->DevicePath, "\\\\?\\hid#vid_05f3&pid_00d2#virtual#{4d1e55b2-f16f-11cf-88cb-001111000030}",
              sizeof d->DevicePath);
    d->Handle = 0;
    d->Version = 0x0100;
    lstrcpynA(d->ManufacturerString, "P. I. Engineering", sizeof d->ManufacturerString);
    lstrcpynA(d->ProductString, "RailDriver", sizeof d->ProductString);
    *count = 1;
    return ERR_NONE;
}

__declspec(dllexport) DWORD __stdcall SetupInterfaceEx(LONG hnd)
{
    log_msg("SetupInterfaceEx(%ld)", (long)hnd);
    if (hnd != 0)
        return ERR_BAD_HANDLE;
    EnterCriticalSection(&g_lock);
    ini_mtime(&g_ini_mtime);
    load_config();
    LeaveCriticalSection(&g_lock);
    start_thread();
    return ERR_NONE;
}

__declspec(dllexport) VOID __stdcall CloseInterface(LONG hnd)
{
    log_msg("CloseInterface(%ld)", (long)hnd);
    stop_thread();
}

__declspec(dllexport) VOID __stdcall CleanupInterface(LONG hnd)
{
    log_msg("CleanupInterface(%ld)", (long)hnd);
    stop_thread();
    g_data_cb = NULL;
    g_error_cb = NULL;
}

__declspec(dllexport) DWORD __stdcall SetDataCallback(LONG hnd, PHIDDataEvent cb)
{
    log_msg("SetDataCallback(%ld, %p)", (long)hnd, (void *)cb);
    if (hnd != 0)
        return ERR_BAD_HANDLE;
    g_data_cb = cb;
    return ERR_NONE;
}

__declspec(dllexport) DWORD __stdcall SetErrorCallback(LONG hnd, PHIDErrorEvent cb)
{
    if (hnd != 0)
        return ERR_BAD_HANDLE;
    g_error_cb = cb;
    return ERR_NONE;
}

__declspec(dllexport) void __stdcall SuppressDuplicateReports(LONG hnd, BOOLEAN supp)
{
    (void)hnd;
    InterlockedExchange(&g_suppress, supp ? 1 : 0);
}

__declspec(dllexport) BOOLEAN __stdcall GetSuppressDuplicateReports(LONG hnd)
{
    (void)hnd;
    return g_suppress != 0;
}

__declspec(dllexport) void __stdcall DisableDataCallback(LONG hnd, BOOLEAN disable)
{
    (void)hnd;
    InterlockedExchange(&g_disabled, disable ? 1 : 0);
}

__declspec(dllexport) BOOLEAN __stdcall IsDataCallbackDisabled(LONG hnd)
{
    (void)hnd;
    return g_disabled != 0;
}

__declspec(dllexport) DWORD __stdcall GetReadLength(LONG hnd)
{
    (void)hnd;
    return READ_LENGTH;
}

__declspec(dllexport) DWORD __stdcall GetWriteLength(LONG hnd)
{
    (void)hnd;
    return WRITE_LENGTH;
}

__declspec(dllexport) DWORD __stdcall ReadData(LONG hnd, UCHAR *data)
{
    if (hnd != 0 || !data)
        return ERR_BAD_HANDLE;
    copy_report(data);
    return ERR_NONE;
}

__declspec(dllexport) DWORD __stdcall ReadLast(LONG hnd, UCHAR *data)
{
    return ReadData(hnd, data);
}

__declspec(dllexport) DWORD __stdcall BlockingReadData(LONG hnd, UCHAR *data, int maxMillis)
{
    (void)maxMillis;
    return ReadData(hnd, data);
}

__declspec(dllexport) DWORD __stdcall ClearBuffer(LONG hnd)
{
    (void)hnd;
    return ERR_NONE;
}

/* Игра пишет сюда показания LED-спидометра RailDriver; выводить их некуда. */
__declspec(dllexport) DWORD __stdcall WriteData(LONG hnd, UCHAR *data)
{
    (void)hnd;
    (void)data;
    return ERR_NONE;
}

__declspec(dllexport) DWORD __stdcall FastWrite(LONG hnd, UCHAR *data)
{
    return WriteData(hnd, data);
}

__declspec(dllexport) DWORD __stdcall SendLEDSausage(LONG hnd)
{
    (void)hnd;
    return ERR_NONE;
}

__declspec(dllexport) DWORD __stdcall GetXKeyVersion(LONG hnd)
{
    (void)hnd;
    return 0x0100;
}

__declspec(dllexport) void __stdcall GetErrorString(int errNumb, char *EString, int size)
{
    if (!EString || size <= 0)
        return;
    const char *msg = errNumb == ERR_NONE       ? "No error"
                    : errNumb == ERR_NO_DEVICES ? "No PI Engineering devices found"
                    : errNumb == ERR_BAD_HANDLE ? "Bad handle"
                                                : "Unknown error";
    lstrcpynA(EString, msg, size);
}

__declspec(dllexport) void __stdcall DongleCheck2(int k0, int k1, int k2, int k3, int n0, int n1, int n2,
                                                  int n3, int *r0, int *r1, int *r2, int *r3)
{
    (void)k0, (void)k1, (void)k2, (void)k3, (void)n0, (void)n1, (void)n2, (void)n3;
    if (r0) *r0 = 0;
    if (r1) *r1 = 0;
    if (r2) *r2 = 0;
    if (r3) *r3 = 0;
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID reserved)
{
    if (reason == DLL_PROCESS_ATTACH) {
        g_module = inst;
        DisableThreadLibraryCalls(inst);
        InitializeCriticalSection(&g_lock);
        g_stop = CreateEventA(NULL, TRUE, FALSE, NULL);
        rd_config_defaults(&g_cfg);
        rd_state_reset(&g_state, &g_cfg);
        init_paths();
        log_msg("PieHid64 (эмуляция RailDriver) загружена");
    } else if (reason == DLL_PROCESS_DETACH && reserved == NULL) {
        /* выгрузка через FreeLibrary: ждать поток в DllMain нельзя, только сигналим */
        if (g_stop)
            SetEvent(g_stop);
    }
    return TRUE;
}
