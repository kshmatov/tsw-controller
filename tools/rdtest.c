/* rdtest: загружает PieHid64.dll так же, как TSW7 (функции по ординалам),
 * находит RailDriver и печатает расшифрованные отчёты.
 *   rdtest <путь к PieHid64.dll> [секунд] */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>

#include "../src/mapper.h"

typedef struct {
    DWORD PID, Usage, UP;
    LONG readSize, writeSize;
    char DevicePath[256];
    DWORD Handle, Version;
    char ManufacturerString[128];
    char ProductString[128];
    char SerialNumberString[128]; /* запас на случай новой раскладки */
} TEnumHIDInfo;

typedef DWORD(__stdcall *PHIDDataEvent)(UCHAR *, DWORD, DWORD);
typedef DWORD(__stdcall *enumerate_fn)(LONG, TEnumHIDInfo *, LONG *);
typedef DWORD(__stdcall *handle_fn)(LONG);
typedef VOID(__stdcall *close_fn)(LONG);
typedef DWORD(__stdcall *set_cb_fn)(LONG, PHIDDataEvent);
typedef void(__stdcall *flag_fn)(LONG, BOOLEAN);

static volatile LONG g_reports;

static DWORD __stdcall on_data(UCHAR *d, DWORD dev, DWORD error)
{
    InterlockedIncrement(&g_reports);
    printf("\r[%lu] ", (unsigned long)dev);
    for (int i = 0; i < RD_CHANNELS; i++)
        printf("%s=%-3u ", rd_channel_name(i), d[1 + i]);
    printf("|");
    int any = 0;
    for (int b = 0; b < RD_BUTTONS; b++)
        if ((d[8 + b / 8] >> (b % 8)) & 1) {
            printf(" %s", rd_button_name(b));
            any = 1;
        }
    printf("%s err=%lu          ", any ? "" : " -", (unsigned long)error);
    fflush(stdout);
    return TRUE;
}

static FARPROC ord(HMODULE h, int n)
{
    FARPROC p = GetProcAddress(h, MAKEINTRESOURCEA(n));
    if (!p) {
        fprintf(stderr, "нет экспорта с ординалом %d\n", n);
        exit(1);
    }
    return p;
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        fprintf(stderr, "использование: rdtest <PieHid64.dll> [секунд]\n");
        return 2;
    }
    SetConsoleOutputCP(CP_UTF8);
    int seconds = argc > 2 ? atoi(argv[2]) : 30;
    HMODULE h = LoadLibraryA(argv[1]);
    if (!h) {
        fprintf(stderr, "LoadLibrary: ошибка %lu\n", GetLastError());
        return 1;
    }

    /* только ординалы, которые импортирует TrainSimWorld.exe */
    enumerate_fn EnumeratePIE = (enumerate_fn)(void *)ord(h, 10);
    handle_fn GetWriteLength = (handle_fn)(void *)ord(h, 18);
    handle_fn SetupInterfaceEx = (handle_fn)(void *)ord(h, 42);
    set_cb_fn SetDataCallback = (set_cb_fn)(void *)ord(h, 24);
    flag_fn SuppressDuplicateReports = (flag_fn)(void *)ord(h, 48);
    flag_fn DisableDataCallback = (flag_fn)(void *)ord(h, 49);
    close_fn CleanupInterface = (close_fn)(void *)ord(h, 20);
    (void)ord(h, 9), (void)ord(h, 14), (void)ord(h, 26), (void)ord(h, 47);

    static TEnumHIDInfo info[128];
    LONG count = 0;
    DWORD r = EnumeratePIE(0x5F3, info, &count);
    printf("EnumeratePIE -> %lu, устройств: %ld\n", (unsigned long)r, (long)count);
    LONG hnd = -1;
    for (LONG i = 0; i < count; i++) {
        DWORD wl = GetWriteLength((LONG)info[i].Handle);
        printf("  #%ld PID=%04lX UP=%lX Usage=%lX read=%ld write=%ld(%lu) handle=%lu '%s' '%s'\n", (long)i,
               (unsigned long)info[i].PID, (unsigned long)info[i].UP, (unsigned long)info[i].Usage,
               (long)info[i].readSize, (long)info[i].writeSize, (unsigned long)wl,
               (unsigned long)info[i].Handle, info[i].ManufacturerString, info[i].ProductString);
        /* те же условия, что проверяет TrainSimWorld.exe */
        if (hnd < 0 && info[i].UP == 0xC && wl == 9 && info[i].PID == 0xD2)
            hnd = (LONG)info[i].Handle;
    }
    if (hnd < 0) {
        printf("RailDriver не найден\n");
        return 1;
    }
    if ((r = SetupInterfaceEx(hnd)) != 0) {
        printf("SetupInterfaceEx -> %lu\n", (unsigned long)r);
        return 1;
    }
    SetDataCallback(hnd, on_data);
    SuppressDuplicateReports(hnd, TRUE);
    DisableDataCallback(hnd, FALSE);

    printf("Читаю отчёты %d с...\n", seconds);
    Sleep((DWORD)seconds * 1000);
    CleanupInterface(hnd);
    printf("\nПолучено отчётов: %ld\n", (long)g_reports);
    return g_reports > 0 ? 0 : 1;
}
