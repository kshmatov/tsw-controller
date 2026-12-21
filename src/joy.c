#include "joy.h"

#include <windows.h>
#include <setupapi.h>
#include <hidsdi.h>
#include <hidpi.h>
#include <stdlib.h>
#include <string.h>

#define MAX_LIST     64
#define MAX_BTN_CAPS 16
#define HAT_USAGE    0x39

typedef struct {
    USHORT index;        /* DataIndex для HidP_GetData */
    LONG min, max;
    USHORT bits;
    UCHAR report_id;
} value_item;

typedef struct {
    USHORT index_min, index_max;
    int base;            /* номер первой кнопки диапазона, с 0 */
    UCHAR report_id;
} button_range;

struct joy_dev {
    HANDLE h;
    PHIDP_PREPARSED_DATA pp;
    HIDP_CAPS caps;
    int num_axes;
    value_item axis[JOY_AXES];
    int has_pov;
    value_item pov;
    int num_ranges;
    button_range btn[MAX_BTN_CAPS];
    HIDP_DATA *data;
    ULONG max_data;
    char *report;
    OVERLAPPED ov;
    int pending;
    joy_state state;
};

static int is_game_controller(const HIDP_CAPS *c)
{
    /* Generic Desktop: Joystick, Game Pad, Multi-axis Controller */
    return c->UsagePage == 1 && (c->Usage == 4 || c->Usage == 5 || c->Usage == 8);
}

/* Собирает оси, hat и кнопки устройства из preparsed data. */
static void describe(joy_dev *d)
{
    HIDP_VALUE_CAPS vc[64];
    USHORT nv = 64;
    if (d->caps.NumberInputValueCaps && HidP_GetValueCaps(HidP_Input, vc, &nv, d->pp) == HIDP_STATUS_SUCCESS) {
        for (int i = 0; i < nv; i++) {
            USHORT first = vc[i].IsRange ? vc[i].Range.DataIndexMin : vc[i].NotRange.DataIndex;
            USHORT last = vc[i].IsRange ? vc[i].Range.DataIndexMax : vc[i].NotRange.DataIndex;
            USHORT usage = vc[i].IsRange ? vc[i].Range.UsageMin : vc[i].NotRange.Usage;
            for (USHORT idx = first; idx <= last; idx++) {
                value_item it = { idx, vc[i].LogicalMin, vc[i].LogicalMax, vc[i].BitSize, vc[i].ReportID };
                if (vc[i].UsagePage == 1 && usage == HAT_USAGE && !d->has_pov) {
                    d->has_pov = 1;
                    d->pov = it;
                } else if (d->num_axes < JOY_AXES) {
                    d->axis[d->num_axes++] = it;
                }
            }
        }
    }

    HIDP_BUTTON_CAPS bc[MAX_BTN_CAPS];
    USHORT nb = MAX_BTN_CAPS;
    int base = 0;
    if (d->caps.NumberInputButtonCaps && HidP_GetButtonCaps(HidP_Input, bc, &nb, d->pp) == HIDP_STATUS_SUCCESS) {
        for (int i = 0; i < nb && base < JOY_BUTTONS; i++) {
            if (bc[i].UsagePage != 9)
                continue;
            button_range *r = &d->btn[d->num_ranges++];
            r->index_min = bc[i].IsRange ? bc[i].Range.DataIndexMin : bc[i].NotRange.DataIndex;
            r->index_max = bc[i].IsRange ? bc[i].Range.DataIndexMax : bc[i].NotRange.DataIndex;
            r->base = base;
            r->report_id = bc[i].ReportID;
            base += r->index_max - r->index_min + 1;
        }
    }
}

static int num_buttons(const joy_dev *d)
{
    int n = 0;
    for (int i = 0; i < d->num_ranges; i++)
        n += d->btn[i].index_max - d->btn[i].index_min + 1;
    return n > JOY_BUTTONS ? JOY_BUTTONS : n;
}

static LONG signed_value(const value_item *it, ULONG raw)
{
    LONG v = (LONG)raw;
    if (it->min < 0 && it->bits > 0 && it->bits < 32 && (raw & (1UL << (it->bits - 1))))
        v -= (LONG)(1UL << it->bits);
    return v;
}

static unsigned norm(const value_item *it, ULONG raw)
{
    LONG v = signed_value(it, raw);
    if (it->max <= it->min)
        return 32768;
    if (v < it->min)
        v = it->min;
    if (v > it->max)
        v = it->max;
    return (unsigned)(((long long)(v - it->min) * 65535) / ((long long)it->max - it->min));
}

static void parse_report(joy_dev *d, DWORD len)
{
    ULONG n = d->max_data;
    if (HidP_GetData(HidP_Input, d->data, &n, d->pp, d->report, len) != HIDP_STATUS_SUCCESS)
        return;
    UCHAR rid = (UCHAR)d->report[0];

    /* в списке только нажатые кнопки — сначала гасим кнопки этого отчёта */
    for (int r = 0; r < d->num_ranges; r++) {
        const button_range *br = &d->btn[r];
        if (br->report_id != rid)
            continue;
        for (int b = br->base; b <= br->base + br->index_max - br->index_min && b < JOY_BUTTONS; b++)
            d->state.buttons[b / 8] &= (unsigned char)~(1u << (b % 8));
    }

    for (ULONG k = 0; k < n; k++) {
        USHORT idx = d->data[k].DataIndex;
        for (int a = 0; a < d->num_axes; a++)
            if (d->axis[a].index == idx)
                d->state.axis[a] = norm(&d->axis[a], d->data[k].RawValue);
        if (d->has_pov && d->pov.index == idx) {
            LONG v = signed_value(&d->pov, d->data[k].RawValue);
            d->state.pov = (v < d->pov.min || v > d->pov.max)
                               ? -1
                               : (int)((long long)(v - d->pov.min) * 36000 / (d->pov.max - d->pov.min + 1));
        }
        for (int r = 0; r < d->num_ranges; r++) {
            const button_range *br = &d->btn[r];
            if (idx >= br->index_min && idx <= br->index_max && d->data[k].On) {
                int b = br->base + idx - br->index_min;
                if (b < JOY_BUTTONS)
                    joy_set_button(&d->state, b);
            }
        }
    }
}

static HANDLE open_shared(const char *path, DWORD access, DWORD flags)
{
    return CreateFileA(path, access, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, flags, NULL);
}

int joy_list(joy_info *out, int max)
{
    GUID guid;
    HidD_GetHidGuid(&guid);
    HDEVINFO set = SetupDiGetClassDevsA(&guid, NULL, NULL, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (set == INVALID_HANDLE_VALUE)
        return 0;
    SP_DEVICE_INTERFACE_DATA ifd = { .cbSize = sizeof ifd };
    int n = 0;

    for (DWORD i = 0; n < max && SetupDiEnumDeviceInterfaces(set, NULL, &guid, i, &ifd); i++) {
        union {
            SP_DEVICE_INTERFACE_DETAIL_DATA_A det;
            char buf[1024];
        } u;
        u.det.cbSize = sizeof u.det;
        if (!SetupDiGetDeviceInterfaceDetailA(set, &ifd, &u.det, sizeof u.buf, NULL, NULL) ||
            strlen(u.det.DevicePath) >= sizeof out->path)
            continue;
        /* доступ 0: описание читается и у устройств, занятых другими */
        HANDLE h = open_shared(u.det.DevicePath, 0, 0);
        if (h == INVALID_HANDLE_VALUE)
            continue;
        joy_dev d = { 0 };
        HIDD_ATTRIBUTES at = { .Size = sizeof at };
        if (HidD_GetAttributes(h, &at) && HidD_GetPreparsedData(h, &d.pp)) {
            if (HidP_GetCaps(d.pp, &d.caps) == HIDP_STATUS_SUCCESS && is_game_controller(&d.caps)) {
                describe(&d);
                joy_info *j = &out[n];
                memset(j, 0, sizeof *j);
                strcpy(j->path, u.det.DevicePath);
                j->vid = at.VendorID;
                j->pid = at.ProductID;
                for (int k = 0; k < n; k++)
                    if (out[k].vid == j->vid && out[k].pid == j->pid)
                        j->collection++;
                WCHAR wname[128] = L"";
                if (HidD_GetProductString(h, wname, sizeof wname))
                    WideCharToMultiByte(CP_UTF8, 0, wname, -1, j->name, sizeof j->name, NULL, NULL);
                j->num_axes = d.num_axes;
                j->num_buttons = num_buttons(&d);
                j->has_pov = d.has_pov;
                n++;
            }
            HidD_FreePreparsedData(d.pp);
        }
        CloseHandle(h);
    }
    SetupDiDestroyDeviceInfoList(set);
    return n;
}

joy_dev *joy_open_path(const char *path)
{
    joy_dev *d = calloc(1, sizeof *d);
    if (!d)
        return NULL;
    d->h = open_shared(path, GENERIC_READ | GENERIC_WRITE, FILE_FLAG_OVERLAPPED);
    if (d->h == INVALID_HANDLE_VALUE)
        d->h = open_shared(path, GENERIC_READ, FILE_FLAG_OVERLAPPED);
    if (d->h == INVALID_HANDLE_VALUE) {
        free(d);
        return NULL;
    }
    if (!HidD_GetPreparsedData(d->h, &d->pp)) {
        CloseHandle(d->h);
        free(d);
        return NULL;
    }
    HidP_GetCaps(d->pp, &d->caps);
    describe(d);
    d->max_data = HidP_MaxDataListLength(HidP_Input, d->pp);
    d->data = calloc(d->max_data ? d->max_data : 1, sizeof *d->data);
    d->report = calloc(d->caps.InputReportByteLength + 1u, 1);
    d->ov.hEvent = CreateEventA(NULL, TRUE, FALSE, NULL);
    d->state.connected = 1;
    d->state.pov = -1;
    if (!d->data || !d->report || !d->ov.hEvent) {
        joy_close(d);
        return NULL;
    }

    /* HID шлёт отчёты только при изменениях — текущее положение рычагов
     * запрашиваем явно для каждого report ID */
    UCHAR ids[MAX_BTN_CAPS + JOY_AXES + 1];
    int nids = 0;
    for (int a = 0; a < d->num_axes; a++)
        ids[nids++] = d->axis[a].report_id;
    for (int r = 0; r < d->num_ranges; r++)
        ids[nids++] = d->btn[r].report_id;
    if (d->has_pov)
        ids[nids++] = d->pov.report_id;
    for (int i = 0; i < nids; i++) {
        int seen = 0;
        for (int k = 0; k < i; k++)
            seen |= ids[k] == ids[i];
        if (seen)
            continue;
        memset(d->report, 0, d->caps.InputReportByteLength);
        d->report[0] = (char)ids[i];
        if (HidD_GetInputReport(d->h, d->report, d->caps.InputReportByteLength))
            parse_report(d, d->caps.InputReportByteLength);
    }
    return d;
}

joy_dev *joy_open(const rd_joy_spec *spec)
{
    if (!spec->used)
        return NULL;
    joy_info *list = malloc(MAX_LIST * sizeof *list);
    if (!list)
        return NULL;
    int n = joy_list(list, MAX_LIST);
    joy_dev *d = NULL;
    for (int i = 0; i < n && !d; i++) {
        if (!spec->by_vidpid ||
            (list[i].vid == spec->vid && list[i].pid == spec->pid && list[i].collection == spec->collection))
            d = joy_open_path(list[i].path);
    }
    free(list);
    return d;
}

int joy_poll(joy_dev *d, joy_state *js)
{
    /* забираем всё, что накопилось с прошлого опроса, но не бесконечно */
    for (int guard = 0; guard < 256; guard++) {
        if (!d->pending) {
            ResetEvent(d->ov.hEvent);
            if (!ReadFile(d->h, d->report, d->caps.InputReportByteLength, NULL, &d->ov) &&
                GetLastError() != ERROR_IO_PENDING)
                return 0;
            d->pending = 1;
        }
        DWORD got;
        if (!GetOverlappedResult(d->h, &d->ov, &got, FALSE)) {
            if (GetLastError() == ERROR_IO_INCOMPLETE)
                break;
            d->pending = 0;
            return 0;
        }
        d->pending = 0;
        parse_report(d, got);
    }
    *js = d->state;
    return 1;
}

void joy_close(joy_dev *d)
{
    if (!d)
        return;
    if (d->pending) {
        DWORD got;
        CancelIo(d->h);
        GetOverlappedResult(d->h, &d->ov, &got, TRUE);
    }
    if (d->ov.hEvent)
        CloseHandle(d->ov.hEvent);
    if (d->pp)
        HidD_FreePreparsedData(d->pp);
    if (d->h && d->h != INVALID_HANDLE_VALUE)
        CloseHandle(d->h);
    free(d->data);
    free(d->report);
    free(d);
}
