#include "mapper.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Порядок аналоговых каналов в отчёте RailDriver (байты 1..7). */
static const char *const channel_names[RD_CHANNELS] = {
    "Reverser", "Throttle", "AutoBrake", "IndBrake", "BailOff", "Wiper", "Lights",
};

/* Номера битов кнопок (байты 8..13), нумерация как в JMRI RailDriver.py.
 * Направления Rocker/Pad взяты из JMRI и на железе не проверены. */
static const char *const button_names[RD_BUTTONS] = {
    "Blue1",  "Blue2",  "Blue3",  "Blue4",  "Blue5",  "Blue6",  "Blue7",
    "Blue8",  "Blue9",  "Blue10", "Blue11", "Blue12", "Blue13", "Blue14",
    "Blue15", "Blue16", "Blue17", "Blue18", "Blue19", "Blue20", "Blue21",
    "Blue22", "Blue23", "Blue24", "Blue25", "Blue26", "Blue27", "Blue28",
    "RockerUp", "RockerDown", "PadUp", "PadRight", "PadDown", "PadLeft",
    "GearUp", "GearDown", "EStopUp", "EStopDown",
    "Alert", "Sand", "Pantograph", "Bell", "HornUp", "HornDown",
};

static const char *const pov_names[4] = { "pov_up", "pov_right", "pov_down", "pov_left" };

const char *rd_channel_name(int i) { return channel_names[i]; }
const char *rd_button_name(int i) { return button_names[i]; }

void rd_config_defaults(rd_config *cfg)
{
    memset(cfg, 0, sizeof *cfg);
    cfg->poll_hz = 100;
    cfg->log = 1;
    cfg->joy[0].used = 1;
    for (int i = 0; i < RD_CHANNELS; i++) {
        rd_channel_cfg *c = &cfg->ch[i];
        c->mode = CH_FIXED;
        c->in_lo = 0;
        c->in_hi = 65535;
        c->out_lo = 0;
        c->out_hi = 255;
        c->dflt = 0;
        c->count = 2;
    }
}

static void add_err(char *err, size_t errlen, int *nerr, int line, const char *fmt, ...)
{
    (*nerr)++;
    if (!err || !errlen)
        return;
    size_t len = strlen(err);
    if (len + 1 >= errlen)
        return;
    int n = snprintf(err + len, errlen - len, "строка %d: ", line);
    if (n < 0 || (size_t)n >= errlen - len)
        return;
    len += (size_t)n;
    va_list ap;
    va_start(ap, fmt);
    n = vsnprintf(err + len, errlen - len, fmt, ap);
    va_end(ap);
    if (n < 0 || (size_t)n >= errlen - len)
        return;
    len += (size_t)n;
    if (len + 1 < errlen) {
        err[len] = '\n';
        err[len + 1] = '\0';
    }
}

static char *trim(char *s)
{
    while (isspace((unsigned char)*s))
        s++;
    char *e = s + strlen(s);
    while (e > s && isspace((unsigned char)e[-1]))
        *--e = '\0';
    return s;
}

static int ieq(const char *a, const char *b)
{
    for (; *a && *b; a++, b++)
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b))
            return 0;
    return *a == *b;
}

/* Следующее слово, разделённое пробелами; *cur сдвигается за него. */
static char *next_token(char **cur)
{
    char *s = *cur;
    while (*s == ' ' || *s == '\t')
        s++;
    if (!*s)
        return NULL;
    char *e = s;
    while (*e && *e != ' ' && *e != '\t')
        e++;
    if (*e)
        *e++ = '\0';
    *cur = e;
    return s;
}

static int prefix_ieq(const char *s, const char *prefix)
{
    for (; *prefix; s++, prefix++)
        if (tolower((unsigned char)*s) != tolower((unsigned char)*prefix))
            return 0;
    return 1;
}

static int parse_int(const char *s, int *out)
{
    char *end;
    long v = strtol(s, &end, 10);
    if (end == s || *end)
        return 0;
    *out = (int)v;
    return 1;
}

/* "a-b" */
static int parse_range(const char *s, int *lo, int *hi)
{
    char buf[32];
    const char *dash = strchr(s, '-');
    if (!dash || (size_t)(dash - s) >= sizeof buf)
        return 0;
    memcpy(buf, s, (size_t)(dash - s));
    buf[dash - s] = '\0';
    return parse_int(buf, lo) && parse_int(dash + 1, hi);
}

/* Источник: [слот.]A<n> (ось с 1), [слот.]<n> (кнопка с 1), [слот.]pov_up|... */
static int parse_source(const char *s, rd_source *src)
{
    memset(src, 0, sizeof *src);
    if (ieq(s, "none"))
        return 1;
    const char *dot = strchr(s, '.');
    if (dot) {
        char buf[8];
        if (dot == s || (size_t)(dot - s) >= sizeof buf)
            return 0;
        memcpy(buf, s, (size_t)(dot - s));
        buf[dot - s] = '\0';
        if (!parse_int(buf, &src->joy) || src->joy < 0 || src->joy >= MAX_JOYS)
            return 0;
        s = dot + 1;
    }
    int n;
    if ((s[0] == 'A' || s[0] == 'a') && parse_int(s + 1, &n) && n >= 1 && n <= JOY_AXES) {
        src->kind = SRC_AXIS;
        src->index = n - 1;
        return 1;
    }
    for (int i = 0; i < 4; i++) {
        if (ieq(s, pov_names[i])) {
            src->kind = SRC_POV;
            src->index = i;
            return 1;
        }
    }
    if (parse_int(s, &n) && n >= 1 && n <= JOY_BUTTONS) {
        src->kind = SRC_BUTTON;
        src->index = n - 1;
        return 1;
    }
    return 0;
}

static int find_name(const char *const *names, int count, const char *key)
{
    for (int i = 0; i < count; i++)
        if (ieq(names[i], key))
            return i;
    return -1;
}

static int clamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

static void parse_channel(rd_channel_cfg *c, char *value, char *err, size_t errlen,
                          int *nerr, int line)
{
    char *cur = value;
    char *tok = next_token(&cur);
    if (!tok) {
        add_err(err, errlen, nerr, line, "пустое значение канала");
        return;
    }
    if (ieq(tok, "steps")) {
        c->mode = CH_STEPS;
    } else if (ieq(tok, "select")) {
        c->mode = CH_SELECT;
        c->count = 0;
    } else if (ieq(tok, "split")) {
        c->mode = CH_SPLIT;
        c->center = 128;
    } else if (ieq(tok, "none") || ieq(tok, "fixed")) {
        c->mode = CH_FIXED;
    } else {
        rd_source src;
        if (!parse_source(tok, &src) || src.kind != SRC_AXIS) {
            add_err(err, errlen, nerr, line, "ожидалась ось, split, steps, select или none: '%s'", tok);
            return;
        }
        c->mode = CH_AXIS;
        c->axis = src;
    }
    while ((tok = next_token(&cur))) {
        char *eq = strchr(tok, '=');
        rd_source src;
        if (!eq && c->mode == CH_SELECT && parse_source(tok, &src) && src.kind != SRC_AXIS &&
            src.kind != SRC_NONE) {
            if (c->count < RD_SELECT_MAX)
                c->select[c->count++] = src;
            else
                add_err(err, errlen, nerr, line, "у select не больше %d позиций", RD_SELECT_MAX);
            continue;
        }
        if (!eq) {
            if (ieq(tok, "invert") && c->mode != CH_SPLIT)
                c->invert = 1;
            else if (ieq(tok, "power_invert") && c->mode == CH_SPLIT)
                c->invert = 1;
            else if (ieq(tok, "brake_invert") && c->mode == CH_SPLIT)
                c->invert2 = 1;
            else
                add_err(err, errlen, nerr, line, "неизвестная опция '%s'", tok);
            continue;
        }
        *eq = '\0';
        const char *k = tok, *v = eq + 1;
        int a, b;
        int is_in = ieq(k, "in"), is_pin = ieq(k, "power_in"), is_bin = ieq(k, "brake_in");
        if ((is_in || ((is_pin || is_bin) && c->mode == CH_SPLIT)) && parse_range(v, &a, &b) && a >= 0 &&
            b <= 100 && a < b) {
            /* in= в split задаёт обе оси сразу */
            if (is_in || is_pin) {
                c->in_lo = a * 65535 / 100;
                c->in_hi = b * 65535 / 100;
            }
            if ((is_in && c->mode == CH_SPLIT) || is_bin) {
                c->in2_lo = a * 65535 / 100;
                c->in2_hi = b * 65535 / 100;
            }
        } else if (c->mode == CH_SPLIT && ieq(k, "power") && parse_source(v, &c->axis) && c->axis.kind == SRC_AXIS) {
        } else if (c->mode == CH_SPLIT && ieq(k, "brake") && parse_source(v, &c->axis2) && c->axis2.kind == SRC_AXIS) {
        } else if (c->mode == CH_SPLIT && ieq(k, "center") && parse_int(v, &a) && a >= 0 && a <= 255) {
            c->center = a;
        } else if (ieq(k, "out") && parse_range(v, &a, &b) && a <= 255 && b <= 255) {
            /* out=255-0 допустимо и работает как invert */
            c->out_lo = a;
            c->out_hi = b;
        } else if (ieq(k, "default") && parse_int(v, &a) && a >= 0 && a <= 255) {
            c->dflt = a;
        } else if (ieq(k, "count") && c->mode != CH_SELECT && parse_int(v, &a) && a >= 2 && a <= 256) {
            c->count = a;
        } else if (ieq(k, "start") && parse_int(v, &a) && a >= 0) {
            c->start = a;
        } else if ((ieq(k, "up") && parse_source(v, &c->up) && c->up.kind != SRC_AXIS) ||
                   (ieq(k, "down") && parse_source(v, &c->down) && c->down.kind != SRC_AXIS)) {
            /* разобрано в условии */
        } else {
            add_err(err, errlen, nerr, line, "неверная опция '%s=%s'", k, v);
        }
    }
    if (c->mode == CH_SPLIT && (c->axis.kind != SRC_AXIS || c->axis2.kind != SRC_AXIS)) {
        add_err(err, errlen, nerr, line, "split: нужны обе оси, power=<ось> и brake=<ось>");
        c->mode = CH_FIXED;
    }
    if (c->mode == CH_SELECT && c->count < 2) {
        add_err(err, errlen, nerr, line, "select: нужно хотя бы две кнопки позиций");
        c->mode = CH_FIXED;
        c->count = 2;
    }
    c->start = clamp(c->start, 0, c->count - 1);
}

int rd_config_parse(rd_config *cfg, const char *text, char *err, size_t errlen)
{
    enum { S_NONE, S_GENERAL, S_JOYSTICKS, S_CHANNELS, S_BUTTONS, S_OTHER } sect = S_NONE;
    int nerr = 0, line = 0;
    int joys_seen = 0;
    if (err && errlen)
        err[0] = '\0';

    const char *p = text;
    while (*p) {
        const char *nl = strchr(p, '\n');
        size_t len = nl ? (size_t)(nl - p) : strlen(p);
        char buf[512];
        line++;
        if (len >= sizeof buf)
            len = sizeof buf - 1;
        memcpy(buf, p, len);
        buf[len] = '\0';
        p = nl ? nl + 1 : p + strlen(p);

        char *cmt = strpbrk(buf, ";#");
        if (cmt)
            *cmt = '\0';
        char *s = trim(buf);
        if (!*s)
            continue;

        if (*s == '[') {
            char *e = strchr(s, ']');
            if (!e) {
                add_err(err, errlen, &nerr, line, "не закрыта секция");
                continue;
            }
            *e = '\0';
            s = trim(s + 1);
            sect = ieq(s, "General")     ? S_GENERAL
                 : ieq(s, "Joysticks")   ? S_JOYSTICKS
                 : ieq(s, "Channels")    ? S_CHANNELS
                 : ieq(s, "Buttons")     ? S_BUTTONS
                                         : S_OTHER;
            if (sect == S_OTHER)
                add_err(err, errlen, &nerr, line, "неизвестная секция [%s]", s);
            continue;
        }

        char *eq = strchr(s, '=');
        if (!eq) {
            add_err(err, errlen, &nerr, line, "ожидалось ключ = значение");
            continue;
        }
        *eq = '\0';
        char *key = trim(s), *value = trim(eq + 1);
        int n;

        switch (sect) {
        case S_GENERAL:
            if (ieq(key, "PollHz") && parse_int(value, &n) && n >= 10 && n <= 1000)
                cfg->poll_hz = n;
            else if (ieq(key, "Log") && parse_int(value, &n))
                cfg->log = n != 0;
            else
                add_err(err, errlen, &nerr, line, "неверный параметр %s", key);
            break;

        case S_JOYSTICKS: {
            int slot, coll = 0;
            unsigned vid, pid;
            if (!parse_int(key, &slot) || slot < 0 || slot >= MAX_JOYS) {
                add_err(err, errlen, &nerr, line, "слот джойстика должен быть 0..%d", MAX_JOYS - 1);
                break;
            }
            /* первая запись секции заменяет слот 0 по умолчанию */
            if (!joys_seen++)
                memset(cfg->joy, 0, sizeof cfg->joy);
            rd_joy_spec *j = &cfg->joy[slot];
            char tail;
            int got = sscanf(value, "%x:%x:%d%c", &vid, &pid, &coll, &tail);
            if ((got == 2 || got == 3) && coll >= 0) {
                j->used = 1;
                j->by_vidpid = 1;
                j->vid = vid;
                j->pid = pid;
                j->collection = coll;
            } else if (ieq(value, "auto")) {
                j->used = 1;
                j->by_vidpid = 0;
            } else {
                add_err(err, errlen, &nerr, line, "ожидался auto или VID:PID[:коллекция]");
            }
            break;
        }

        case S_CHANNELS: {
            int i = find_name(channel_names, RD_CHANNELS, key);
            if (i < 0) {
                add_err(err, errlen, &nerr, line, "неизвестный канал %s", key);
                break;
            }
            rd_channel_cfg *c = &cfg->ch[i];
            int dflt = c->dflt;
            memset(c, 0, sizeof *c);
            c->in_hi = 65535;
            c->in2_hi = 65535;
            c->out_hi = 255;
            c->dflt = dflt;
            c->count = 2;
            parse_channel(c, value, err, errlen, &nerr, line);
            break;
        }

        case S_BUTTONS: {
            int i = find_name(button_names, RD_BUTTONS, key);
            if (i < 0 && prefix_ieq(key, "Bit") && parse_int(key + 3, &n) && n >= 0 && n < RD_BUTTONS)
                i = n;
            if (i < 0) {
                add_err(err, errlen, &nerr, line, "неизвестная кнопка RailDriver %s", key);
                break;
            }
            rd_source src;
            if (!parse_source(value, &src) || src.kind == SRC_AXIS)
                add_err(err, errlen, &nerr, line, "ожидалась кнопка или pov: '%s'", value);
            else
                cfg->button[i] = src;
            break;
        }

        case S_NONE:
            add_err(err, errlen, &nerr, line, "параметр вне секции");
            break;
        case S_OTHER:
            break;
        }
    }
    return nerr;
}

void rd_state_reset(rd_state *st, const rd_config *cfg)
{
    memset(st, 0, sizeof *st);
    for (int i = 0; i < RD_CHANNELS; i++)
        st->pos[i] = cfg->ch[i].start;
}

static int pov_dir_active(int pov, int dir)
{
    if (pov < 0)
        return 0;
    /* окно ±67.5°, чтобы диагонали включали оба направления */
    int center = dir * 9000;
    int d = abs(pov - center) % 36000;
    if (d > 18000)
        d = 36000 - d;
    return d <= 6750;
}

static int source_pressed(const rd_source *src, const joy_state js[MAX_JOYS])
{
    const joy_state *j = &js[src->joy];
    if (!j->connected)
        return 0;
    switch (src->kind) {
    case SRC_BUTTON: return joy_button(j, src->index);
    case SRC_POV:    return pov_dir_active(j->pov, src->index);
    default:         return 0;
    }
}

/* Положение оси внутри рабочего участка: 0..*span, или -1, если джойстик отключён. */
static int axis_pos(const joy_state js[MAX_JOYS], const rd_source *src, int invert, int lo, int hi, int *span)
{
    *span = hi - lo;
    if (!js[src->joy].connected)
        return -1;
    int t = clamp((int)js[src->joy].axis[src->index], lo, hi) - lo;
    return invert ? *span - t : t;
}

static int scale(int t_num, int t_den, int lo, int hi)
{
    /* lo + (hi-lo)*t с округлением; hi может быть меньше lo */
    long d = (long)(hi - lo) * t_num;
    long half = t_den / 2;
    return lo + (int)(d >= 0 ? (d + half) / t_den : -((-d + half) / t_den));
}

void rd_build_report(const rd_config *cfg, rd_state *st,
                     const joy_state js[MAX_JOYS], unsigned char out[RD_REPORT_LEN])
{
    memset(out, 0, RD_REPORT_LEN);

    for (int i = 0; i < RD_CHANNELS; i++) {
        const rd_channel_cfg *c = &cfg->ch[i];
        int v = c->dflt;
        int span, t;
        if (c->mode == CH_AXIS && (t = axis_pos(js, &c->axis, c->invert, c->in_lo, c->in_hi, &span)) >= 0) {
            v = scale(t, span, c->out_lo, c->out_hi);
        } else if (c->mode == CH_SPLIT) {
            /* приоритет у тяги: тормозная ось учитывается, только когда тяга в нуле */
            int span2;
            int p = axis_pos(js, &c->axis, c->invert, c->in_lo, c->in_hi, &span);
            int b = axis_pos(js, &c->axis2, c->invert2, c->in2_lo, c->in2_hi, &span2);
            if (p > 0)
                v = scale(p, span, c->center, c->out_hi);
            else if (b >= 0)
                v = scale(b, span2, c->center, c->out_lo);
            else
                v = c->center;
        } else if (c->mode == CH_STEPS) {
            int up = source_pressed(&c->up, js);
            int down = source_pressed(&c->down, js);
            if (up && !st->prev_up[i] && st->pos[i] < c->count - 1)
                st->pos[i]++;
            if (down && !st->prev_down[i] && st->pos[i] > 0)
                st->pos[i]--;
            st->prev_up[i] = up;
            st->prev_down[i] = down;
            v = scale(st->pos[i], c->count - 1, c->out_lo, c->out_hi);
        } else if (c->mode == CH_SELECT) {
            /* галетный переключатель: позиция — первая нажатая кнопка,
             * между щелчками (ни одна не нажата) остаётся прежней */
            for (int k = 0; k < c->count; k++)
                if (source_pressed(&c->select[k], js)) {
                    st->pos[i] = k;
                    break;
                }
            v = scale(st->pos[i], c->count - 1, c->out_lo, c->out_hi);
        }
        out[1 + i] = (unsigned char)clamp(v, 0, 255);
    }

    for (int b = 0; b < RD_BUTTONS; b++)
        if (cfg->button[b].kind != SRC_NONE && source_pressed(&cfg->button[b], js))
            out[8 + b / 8] |= (unsigned char)(1u << (b % 8));
}
