/* Чтение джойстиков напрямую через HID (hid.dll).
 * Оси нумеруются в порядке HID-дескриптора, поэтому видны и оси без
 * стандартной метки (у VKB usage 0), которые теряют WinMM и DirectInput. */
#ifndef JOY_H
#define JOY_H

#include "mapper.h"

typedef struct {
    char path[512];
    unsigned vid, pid;
    int collection;      /* номер коллекции среди устройств с тем же VID:PID */
    char name[128];
    int num_axes, num_buttons, has_pov;
} joy_info;

typedef struct joy_dev joy_dev;

/* Перечисляет HID-джойстики и геймпады, возвращает их число. */
int joy_list(joy_info *out, int max);

/* Открывает устройство по слоту конфигурации; NULL, если не найдено. */
joy_dev *joy_open(const rd_joy_spec *spec);
joy_dev *joy_open_path(const char *path);

/* Забирает накопившиеся отчёты и выдаёт текущее состояние.
 * Возвращает 0, если устройство отключилось (тогда нужен joy_close). */
int joy_poll(joy_dev *d, joy_state *js);

void joy_close(joy_dev *d);

#endif
