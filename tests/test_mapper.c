#include <stdio.h>
#include <string.h>

#include "../src/mapper.h"

static int failures;

#define CHECK(cond)                                                     \
    do {                                                                \
        if (!(cond)) {                                                  \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);      \
            failures++;                                                 \
        }                                                               \
    } while (0)

static void press(joy_state *js, int button) /* button с 1 */
{
    memset(js->buttons, 0, sizeof js->buttons);
    joy_set_button(js, button - 1);
}

static void release(joy_state *js) { memset(js->buttons, 0, sizeof js->buttons); }

static void parse_ok(rd_config *cfg, const char *ini)
{
    char err[1024];
    rd_config_defaults(cfg);
    int n = rd_config_parse(cfg, ini, err, sizeof err);
    if (n)
        printf("неожиданные ошибки:\n%s", err);
    CHECK(n == 0);
}

static void test_axis_mapping(void)
{
    rd_config cfg;
    rd_state st;
    joy_state js[MAX_JOYS] = { 0 };
    unsigned char r[RD_REPORT_LEN];

    parse_ok(&cfg, "[Channels]\n"
                   "Throttle = A2 invert\n"
                   "AutoBrake = 1.A3 in=10-90 out=0-200\n"
                   "Reverser = none default=128\n");
    rd_state_reset(&st, &cfg);
    js[0].connected = 1;
    js[1].connected = 1;

    js[0].axis[1] = 0;
    js[1].axis[2] = 65535 / 2;
    rd_build_report(&cfg, &st, js, r);
    CHECK(r[0] == 0);
    CHECK(r[1] == 128);
    CHECK(r[2] == 255);
    CHECK(r[3] == 100);

    js[0].axis[1] = 65535;
    js[1].axis[2] = 0; /* ниже in=10% — прижимается к out_lo */
    rd_build_report(&cfg, &st, js, r);
    CHECK(r[2] == 0);
    CHECK(r[3] == 0);

    js[1].connected = 0; /* отключённый джойстик — значение по умолчанию */
    rd_build_report(&cfg, &st, js, r);
    CHECK(r[3] == 0);
}

static void test_steps(void)
{
    rd_config cfg;
    rd_state st;
    joy_state js[MAX_JOYS] = { 0 };
    unsigned char r[RD_REPORT_LEN];

    parse_ok(&cfg, "[Channels]\nReverser = steps up=5 down=6 count=3 start=1\n");
    rd_state_reset(&st, &cfg);
    js[0].connected = 1;

    rd_build_report(&cfg, &st, js, r);
    CHECK(r[1] == 128);

    press(&js[0], 5);
    rd_build_report(&cfg, &st, js, r);
    CHECK(r[1] == 255);
    rd_build_report(&cfg, &st, js, r); /* удержание не двигает дальше */
    CHECK(r[1] == 255);

    release(&js[0]);
    rd_build_report(&cfg, &st, js, r);
    press(&js[0], 5); /* упор в последнюю позицию */
    rd_build_report(&cfg, &st, js, r);
    CHECK(r[1] == 255);

    press(&js[0], 6);
    rd_build_report(&cfg, &st, js, r);
    release(&js[0]);
    rd_build_report(&cfg, &st, js, r);
    press(&js[0], 6);
    rd_build_report(&cfg, &st, js, r);
    CHECK(r[1] == 0);
}

static void test_buttons(void)
{
    rd_config cfg;
    rd_state st;
    joy_state js[MAX_JOYS] = { 0 };
    unsigned char r[RD_REPORT_LEN];

    parse_ok(&cfg, "[Joysticks]\n0 = 044F:B10A\n1 = 231d:2214:1\n"
                   "[Buttons]\nAlert = 1\nBlue1 = 1.2\nHornUp = pov_up\nBit43 = pov_down\n");
    CHECK(cfg.joy[0].by_vidpid && cfg.joy[0].vid == 0x044F && cfg.joy[0].pid == 0xB10A);
    CHECK(cfg.joy[0].collection == 0);
    CHECK(cfg.joy[1].by_vidpid && cfg.joy[1].vid == 0x231D && cfg.joy[1].collection == 1);
    CHECK(!cfg.joy[2].used);

    rd_config def;
    rd_config_defaults(&def);
    CHECK(def.joy[0].used && !def.joy[0].by_vidpid);
    rd_state_reset(&st, &cfg);
    js[0].connected = js[1].connected = 1;
    js[0].pov = js[1].pov = -1;

    press(&js[0], 1);
    rd_build_report(&cfg, &st, js, r);
    CHECK(r[12] == 0x40); /* Alert — бит 38, как на настоящем RailDriver */
    CHECK(r[8] == 0);

    press(&js[1], 2);
    js[0].pov = 4500; /* диагональ вверх-вправо */
    rd_build_report(&cfg, &st, js, r);
    CHECK(r[8] == 0x01);
    CHECK(r[13] == 0x04);

    js[0].pov = 18000;
    release(&js[0]);
    release(&js[1]);
    rd_build_report(&cfg, &st, js, r);
    CHECK(r[12] == 0);
    CHECK(r[13] == 0x08);
}

static void test_errors(void)
{
    rd_config cfg;
    char err[1024];
    rd_config_defaults(&cfg);
    int n = rd_config_parse(&cfg,
                            "[Channels]\nFoo = A1\nThrottle = Q\n"
                            "[Buttons]\nAlert = A1\n[Joysticks]\n9 = auto\n",
                            err, sizeof err);
    CHECK(n == 4);
    CHECK(strstr(err, "строка 2") != NULL);
}

static void test_select_and_high_buttons(void)
{
    rd_config cfg;
    rd_state st;
    joy_state js[MAX_JOYS] = { 0 };
    unsigned char r[RD_REPORT_LEN];

    parse_ok(&cfg, "[Channels]\nLights = select 13 18 22 start=0\n"
                   "Throttle = A16\n"
                   "[Buttons]\nSand = 128\n");
    rd_state_reset(&st, &cfg);
    js[0].connected = 1;
    js[0].pov = -1;
    js[0].axis[15] = 65535;

    rd_build_report(&cfg, &st, js, r);
    CHECK(r[7] == 0);
    CHECK(r[2] == 255);

    press(&js[0], 22);
    rd_build_report(&cfg, &st, js, r);
    CHECK(r[7] == 255);
    release(&js[0]); /* между щелчками галетника — позиция сохраняется */
    rd_build_report(&cfg, &st, js, r);
    CHECK(r[7] == 255);
    press(&js[0], 18);
    rd_build_report(&cfg, &st, js, r);
    CHECK(r[7] == 128);

    press(&js[0], 128);
    rd_build_report(&cfg, &st, js, r);
    CHECK(r[12] == 0x80); /* Sand — бит 39 */

    char err[256];
    rd_config_defaults(&cfg);
    CHECK(rd_config_parse(&cfg, "[Channels]\nWiper = select 1\n", err, sizeof err) == 1);
    CHECK(cfg.ch[5].mode == CH_FIXED);
}

static void test_split_throttle(void)
{
    rd_config cfg;
    rd_state st;
    joy_state js[MAX_JOYS] = { 0 };
    unsigned char r[RD_REPORT_LEN];

    parse_ok(&cfg, "[Channels]\nThrottle = split power=A1 brake=1.A2 power_in=10-100 brake_invert\n");
    CHECK(cfg.ch[1].mode == CH_SPLIT && cfg.ch[1].center == 128);
    rd_state_reset(&st, &cfg);
    js[0].connected = js[1].connected = 1;

    /* тяга в нуле (ниже порога 10%), тормоз отпущен (с инверсией — ось на 100%) */
    js[0].axis[0] = 3000;
    js[1].axis[1] = 65535;
    rd_build_report(&cfg, &st, js, r);
    CHECK(r[2] == 128);

    /* тяга в нуле, тормоз полностью */
    js[1].axis[1] = 0;
    rd_build_report(&cfg, &st, js, r);
    CHECK(r[2] == 0);

    /* тяга полностью — тормоз игнорируется */
    js[0].axis[0] = 65535;
    rd_build_report(&cfg, &st, js, r);
    CHECK(r[2] == 255);

    /* тяга на половине рабочего участка */
    js[0].axis[0] = 6553 + (65535 - 6553) / 2;
    rd_build_report(&cfg, &st, js, r);
    CHECK(r[2] == 192);

    /* джойстик тормоза отключён, тяга в нуле — нейтраль */
    js[0].axis[0] = 0;
    js[1].connected = 0;
    rd_build_report(&cfg, &st, js, r);
    CHECK(r[2] == 128);

    char err[512];
    rd_config_defaults(&cfg);
    CHECK(rd_config_parse(&cfg, "[Channels]\nThrottle = split power=A1\n", err, sizeof err) == 1);
    CHECK(cfg.ch[1].mode == CH_FIXED);
    rd_config_defaults(&cfg);
    CHECK(rd_config_parse(&cfg, "[Channels]\nThrottle = split power=A1 brake=A2 invert\n", err, sizeof err) == 1);
    rd_config_defaults(&cfg);
    CHECK(rd_config_parse(&cfg, "[Channels]\nThrottle = A1 power_in=5-95\n", err, sizeof err) == 1);
}

int main(void)
{
    test_split_throttle();
    test_select_and_high_buttons();
    test_axis_mapping();
    test_steps();
    test_buttons();
    test_errors();
    if (!failures)
        printf("OK\n");
    return failures != 0;
}
