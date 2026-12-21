/* Преобразование состояния джойстиков в отчёт RailDriver.
 * Модуль не зависит от Windows, поэтому тестируется нативно. */
#ifndef MAPPER_H
#define MAPPER_H

#include <stddef.h>

#define RD_REPORT_LEN 15
#define RD_CHANNELS   7
#define RD_BUTTONS    44
#define MAX_JOYS      4
#define JOY_AXES      16
#define JOY_BUTTONS   128

/* Оси нормализованы в 0..65535 и нумеруются в порядке HID-дескриптора,
 * buttons — битовая маска (бит 0 = кнопка 1), pov — сотые доли градуса
 * или -1, если хатка в центре. */
typedef struct {
    int connected;
    unsigned axis[JOY_AXES];
    unsigned char buttons[JOY_BUTTONS / 8];
    int pov;
} joy_state;

static inline int joy_button(const joy_state *js, int i) { return (js->buttons[i / 8] >> (i % 8)) & 1; }
static inline void joy_set_button(joy_state *js, int i) { js->buttons[i / 8] |= (unsigned char)(1u << (i % 8)); }

typedef enum { SRC_NONE = 0, SRC_AXIS, SRC_BUTTON, SRC_POV } src_kind;

typedef struct {
    src_kind kind;
    int joy;    /* слот джойстика 0..MAX_JOYS-1 */
    int index;  /* номер оси, кнопки (с 0) или направления POV 0..3 */
} rd_source;

typedef enum { CH_FIXED = 0, CH_AXIS, CH_STEPS, CH_SELECT, CH_SPLIT } ch_mode;

#define RD_SELECT_MAX 12

typedef struct {
    ch_mode mode;
    rd_source axis;
    int invert;
    int in_lo, in_hi;    /* рабочий диапазон оси, 0..65535 */
    int out_lo, out_hi;  /* диапазон выходного байта, 0..255 */
    int dflt;            /* значение для CH_FIXED и при отключённом джойстике */
    rd_source up, down;  /* CH_STEPS: кнопки шага */
    int count, start;    /* CH_STEPS/CH_SELECT: число позиций и стартовая позиция */
    rd_source select[RD_SELECT_MAX]; /* CH_SELECT: кнопка на каждую позицию */
    /* CH_SPLIT: axis/invert/in_* — ось тяги (center..out_hi),
     * axis2/invert2/in2_* — ось тормоза (center..out_lo) */
    rd_source axis2;
    int invert2;
    int in2_lo, in2_hi;
    int center;
} rd_channel_cfg;

typedef struct {
    int used;
    int by_vidpid;
    unsigned vid, pid;
    int collection;      /* номер HID-коллекции устройства с этим VID:PID, с 0 */
} rd_joy_spec;

typedef struct {
    int poll_hz;
    int log;
    rd_joy_spec joy[MAX_JOYS];
    rd_channel_cfg ch[RD_CHANNELS];
    rd_source button[RD_BUTTONS];
} rd_config;

typedef struct {
    int pos[RD_CHANNELS];
    int prev_up[RD_CHANNELS], prev_down[RD_CHANNELS];
} rd_state;

void rd_config_defaults(rd_config *cfg);
/* Разбирает INI поверх текущих значений cfg. Возвращает число ошибок,
 * их описания дописываются в err. */
int rd_config_parse(rd_config *cfg, const char *text, char *err, size_t errlen);
void rd_state_reset(rd_state *st, const rd_config *cfg);
void rd_build_report(const rd_config *cfg, rd_state *st,
                     const joy_state js[MAX_JOYS], unsigned char out[RD_REPORT_LEN]);

const char *rd_channel_name(int i);
const char *rd_button_name(int i);

#endif
