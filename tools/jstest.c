/* jstest: список HID-джойстиков и живые значения осей/кнопок,
 * чтобы понять, что писать в PieHid64.ini.
 *   jstest          — список
 *   jstest <номер>  — показания устройства из списка, выход по Ctrl+C */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>

#include "../src/joy.h"

int main(int argc, char **argv)
{
    SetConsoleOutputCP(CP_UTF8);
    static joy_info list[64];
    int n = joy_list(list, 64);

    if (argc < 2) {
        if (!n)
            printf("Джойстики не найдены.\n");
        for (int i = 0; i < n; i++)
            printf("#%d  %04X:%04X:%d  осей %-2d кнопок %-3d %s  %s\n", i, list[i].vid, list[i].pid,
                   list[i].collection, list[i].num_axes, list[i].num_buttons, list[i].has_pov ? "POV" : "   ",
                   list[i].name);
        printf("\nВ [Joysticks] пишется VID:PID (или VID:PID:коллекция, если их несколько).\n"
               "Запустите 'jstest <номер>', чтобы смотреть значения.\n");
        return 0;
    }

    int i = atoi(argv[1]);
    if (i < 0 || i >= n) {
        printf("нет устройства #%d\n", i);
        return 1;
    }
    joy_dev *d = joy_open_path(list[i].path);
    if (!d) {
        printf("не удалось открыть #%d\n", i);
        return 1;
    }
    for (;;) {
        joy_state js;
        if (!joy_poll(d, &js)) {
            printf("\nустройство отключено\n");
            return 1;
        }
        printf("\r");
        for (int a = 0; a < list[i].num_axes; a++)
            printf("A%d=%3u%% ", a + 1, js.axis[a] * 100 / 65535);
        if (list[i].has_pov)
            printf("pov=%-5d ", js.pov);
        printf("кнопки:");
        int any = 0;
        for (int b = 0; b < JOY_BUTTONS; b++)
            if (joy_button(&js, b)) {
                printf(" %d", b + 1);
                any = 1;
            }
        printf("%s          ", any ? "" : " -");
        fflush(stdout);
        Sleep(30);
    }
}
