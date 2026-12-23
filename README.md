# tsw-controller: любой джойстик как RailDriver для Train Sim World 7

[English version below](#english)

Замена `PieHid64.dll`. Через эту библиотеку из SDK P.I. Engineering игра общается
с контроллером RailDriver. С заменой игра видит подключённый RailDriver, а значения
рычагов и кнопок DLL берёт с обычных джойстиков, РУДов и панелей по настройкам
из `PieHid64.ini`.

- Не нужны драйверы, фоновые программы и эмуляция клавиатуры.
- Работает с любыми HID-джойстиками и геймпадами, до 4 устройств одновременно.
  Видит и оси без стандартной HID-метки, например у VKB GNX (THQ, SEM-V),
  которые теряют WinMM и DirectInput.
- RailDriver поддерживается игрой для всех поездов единообразно, так что
  профили под каждый локомотив не нужны.
- Режимы назначения: ось, ось тяги + ось тормоза с приоритетом тяги
  (`split`), шаги по кнопкам (`steps`), многопозиционный переключатель (`select`).
- Настройки перечитываются на лету, их можно править прямо во время игры.

Статус: TSW7 (Steam, Windows) принимает эмулированный RailDriver и получает от него
отчёты; разрабатывалось с VKB GNX THQ + SEM-V. Управление поездами в игре пока
проверено не полностью.

## Быстрый старт

1. Скачайте архив со страницы [Releases](https://github.com/kshmatov/tsw-controller/releases)
   или соберите проект сами (см. [Сборка](#сборка)), файлы появятся в `build/`.
2. Откройте папку игры:
   `<Steam>\steamapps\common\Train Sim World 7\WindowsNoEditor\TS2Prototype\Binaries\ThirdParty\PieHid\Binaries`
3. Переименуйте оригинальный `PieHid64.dll` (71 КБ) в `PieHid64.dll.orig`.
4. Скопируйте туда `PieHid64.dll`, `PieHid64.ini`, `jstest.exe` и `rdtest.exe`.
5. Запустите `jstest.exe`: он покажет устройства и их `VID:PID`. Впишите нужное
   в `[Joysticks]` в `PieHid64.ini`.
6. Запустите `jstest.exe 0`, двигайте рычаги и нажимайте кнопки. Номера осей
   (`A1`…`A16`) и кнопок (`1`…`128`) впишите в `[Channels]` и `[Buttons]`.
7. Запустите игру и в настройках управления откалибруйте RailDriver.

**Откат:** удалите `PieHid64.dll` и верните оригиналу имя `PieHid64.dll`.
Проверка целостности файлов в Steam и обновления игры тоже восстановят оригинал,
тогда DLL нужно скопировать заново.

## Настройка

Полное описание формата с комментариями к каждому параметру находится в самом
[`PieHid64.ini`](PieHid64.ini). Кратко:

```ini
[Joysticks]
0 = 231D:2214                 ; слот 0 — устройство по VID:PID (или auto)

[Channels]
; тяга и динамический тормоз на разных рычагах, приоритет у тяги
Throttle  = split power=A1 brake=A2 power_in=3-100 brake_in=3-100
AutoBrake = A3                ; кран машиниста
IndBrake  = A4 invert         ; вспомогательный тормоз, ось развёрнута
Reverser  = steps up=5 down=6 count=3 start=1   ; реверсор на двух кнопках
Lights    = select 13 14 15   ; прожектор на галетном переключателе

[Buttons]
Alert  = 1                    ; бдительность
HornUp = 2                    ; гудок
Sand   = 1.7                  ; песок, кнопка 7 на джойстике из слота 1
```

### Каналы (рычаги и переключатели RailDriver)

| Имя | Что это |
|---|---|
| `Reverser` | реверсор |
| `Throttle` | контроллер тяги (на RailDriver комбинированный: тяга / дин. тормоз) |
| `AutoBrake` | кран машиниста |
| `IndBrake` | кран вспомогательного тормоза |
| `BailOff` | отпуск тормозов локомотива |
| `Wiper` | переключатель стеклоочистителей |
| `Lights` | переключатель прожектора |

Режимы канала:

| Режим | Синтаксис |
|---|---|
| ось | `A1 [invert] [in=5-95] [out=0-255]` |
| две оси | `split power=A1 brake=A2 [power_in=..] [brake_in=..] [power_invert] [brake_invert] [center=128]` |
| шаги | `steps up=<кнопка> down=<кнопка> count=N [start=K]` |
| переключатель | `select <кнопка> <кнопка> ... [start=K]` |
| константа | `none default=N` |

В режиме `split` ось тяги даёт значения от `center` вверх, ось тормоза — от
`center` вниз. Пока тяга выше нуля (нижней границы `power_in`), тормозная ось
не учитывается.

### Кнопки

`Blue1`…`Blue28`, `RockerUp`, `RockerDown`, `PadUp`, `PadRight`, `PadDown`,
`PadLeft`, `GearUp`, `GearDown`, `EStopUp`, `EStopDown`, `Alert`, `Sand`,
`Pantograph`, `Bell`, `HornUp`, `HornDown`. Вместо имён можно писать `Bit0`…`Bit43`.

Источник для кнопки — номер кнопки джойстика `1`…`128` или направление хатки
`pov_up` / `pov_down` / `pov_left` / `pov_right`. Префикс `N.` выбирает слот
устройства (`1.5`, `1.A3`).

### Утилиты

- `jstest.exe` — список HID-джойстиков; `jstest.exe <номер>` — живые значения осей
  и нажатых кнопок.
- `rdtest.exe <PieHid64.dll> [секунд]` — загружает DLL так же, как игра (по ординалам,
  с теми же проверками устройства), и печатает расшифрованные отчёты RailDriver.
  Удобно проверять настройки без запуска TSW.
- `PieHid64.log` рядом с DLL — подключение устройств и ошибки в `PieHid64.ini`.

## Сборка

Собирается кросс-компилятором mingw-w64 из Linux или WSL:

```
sudo apt install gcc-mingw-w64-x86-64 make
make          # build/PieHid64.dll, jstest.exe, rdtest.exe, PieHid64.ini
make test     # юнит-тесты разбора настроек и построения отчёта (нативный gcc)
```

Релиз: `git tag v1.0 && git push origin v1.0`. GitHub Actions
(`.github/workflows/release.yml`) прогонит тесты, соберёт архив и опубликует его в Releases.

## Как это устроено

- `TrainSimWorld.exe` загружает `PIEHID64.DLL` через delay-load и импортирует 11 функций
  **по ординалам**, а не по именам. Замена экспортирует все 22 функции оригинала
  с теми же номерами (`src/piehid64.def`), сигнатуры — по `PieHid64.h` из
  [PI Engineering SDK](https://github.com/piengineering/PI-Engineering-SDK).
- `EnumeratePIE` сообщает об одном устройстве: VID `05F3`, PID `00D2`, usage page `0xC`.
  Игра принимает RailDriver, только если `UP == 0xC`, `GetWriteLength() == 9`
  и `PID == 0xD2` (найдено дизассемблированием `TrainSimWorld.exe`).
- После `SetupInterfaceEx` фоновый поток читает HID-отчёты джойстиков через `hid.dll`
  (`HidP_GetData`, оси нумеруются по порядку в дескрипторе) с частотой `PollHz`,
  строит 15-байтный отчёт RailDriver и вызывает callback игры, когда отчёт меняется.
- Отчёт: байт 0 — report ID, 1…7 — Reverser, Throttle, AutoBrake, IndBrake, BailOff,
  Wiper, Lights (0…255), 8…13 — биты кнопок (нумерация как в JMRI `RailDriver.py`).
- `WriteData` (вывод на LED-спидометр RailDriver) принимается и игнорируется.

Структура:

```
src/shim.c        экспорты PieHid64.dll, поток опроса, загрузка настроек, лог
src/piehid64.def  таблица экспортов с ординалами оригинала
src/joy.c         чтение HID-джойстиков (hid.dll, setupapi)
src/mapper.c      разбор PieHid64.ini и построение отчёта RailDriver (без Windows API)
tools/jstest.c    просмотр джойстиков
tools/rdtest.c    загрузка DLL «как игра» и печать отчётов
tests/            юнит-тесты mapper
```

## Ограничения

- До 16 осей и 128 кнопок на HID-коллекцию, до 4 устройств.
- Направления `RockerUp`/`RockerDown`/`Pad*` взяты из JMRI и на настоящем RailDriver
  не проверены.
- Вывод на LED-спидометр не поддерживается.
- Игра обновляется — DLL может понадобиться скопировать заново; если DTG изменит
  проверки устройства или набор импортов, потребуется доработка.

---

# English

# tsw-controller: any joystick as a RailDriver for Train Sim World 7

A drop-in replacement for `PieHid64.dll`, the P.I. Engineering SDK library the game
uses to talk to the RailDriver controller. With the replacement in place the game
sees a connected RailDriver, while the DLL takes lever and button values from
ordinary joysticks, throttles and panels according to `PieHid64.ini`.

- No drivers, background programs or keyboard emulation required.
- Works with any HID joysticks and gamepads, up to 4 devices at once.
  Also picks up axes without a standard HID usage, e.g. on VKB GNX (THQ, SEM-V),
  which WinMM and DirectInput lose.
- The game supports RailDriver uniformly for all trains, so no per-locomotive
  profiles are needed.
- Mapping modes: axis, power axis + brake axis with power priority
  (`split`), button steps (`steps`), multi-position selector (`select`).
- Settings are reloaded on the fly, so you can edit them while the game is running.

Status: TSW7 (Steam, Windows) accepts the emulated RailDriver and receives reports
from it; developed with VKB GNX THQ + SEM-V. Train control in the game has not been
fully tested yet.

## Quick start

1. Download the archive from [Releases](https://github.com/kshmatov/tsw-controller/releases)
   or build the project yourself (see [Building](#building)); the files will appear in `build/`.
2. Open the game folder:
   `<Steam>\steamapps\common\Train Sim World 7\WindowsNoEditor\TS2Prototype\Binaries\ThirdParty\PieHid\Binaries`
3. Rename the original `PieHid64.dll` (71 KB) to `PieHid64.dll.orig`.
4. Copy `PieHid64.dll`, `PieHid64.ini`, `jstest.exe` and `rdtest.exe` there.
5. Run `jstest.exe`: it lists devices and their `VID:PID`. Put the ones you need
   into `[Joysticks]` in `PieHid64.ini`.
6. Run `jstest.exe 0`, move the levers and press the buttons. Write the axis
   (`A1`…`A16`) and button (`1`…`128`) numbers into `[Channels]` and `[Buttons]`.
7. Start the game and calibrate the RailDriver in the controls settings.

**Rollback:** delete `PieHid64.dll` and rename the original back to `PieHid64.dll`.
Verifying game files in Steam and game updates also restore the original; in that
case copy the DLL again.

## Configuration

The full format description, with comments for every parameter, is in
[`PieHid64.ini`](PieHid64.ini) itself. In short:

```ini
[Joysticks]
0 = 231D:2214                 ; slot 0 — device by VID:PID (or auto)

[Channels]
; power and dynamic brake on separate levers, power has priority
Throttle  = split power=A1 brake=A2 power_in=3-100 brake_in=3-100
AutoBrake = A3                ; train brake
IndBrake  = A4 invert         ; independent brake, inverted axis
Reverser  = steps up=5 down=6 count=3 start=1   ; reverser on two buttons
Lights    = select 13 14 15   ; headlights on a rotary switch

[Buttons]
Alert  = 1                    ; alerter (vigilance)
HornUp = 2                    ; horn
Sand   = 1.7                  ; sander, button 7 on the joystick in slot 1
```

### Channels (RailDriver levers and switches)

| Name | What it is |
|---|---|
| `Reverser` | reverser |
| `Throttle` | throttle (combined on the RailDriver: power / dynamic brake) |
| `AutoBrake` | automatic (train) brake |
| `IndBrake` | independent brake |
| `BailOff` | locomotive brake bail-off |
| `Wiper` | wiper switch |
| `Lights` | headlight switch |

Channel modes:

| Mode | Syntax |
|---|---|
| axis | `A1 [invert] [in=5-95] [out=0-255]` |
| two axes | `split power=A1 brake=A2 [power_in=..] [brake_in=..] [power_invert] [brake_invert] [center=128]` |
| steps | `steps up=<button> down=<button> count=N [start=K]` |
| selector | `select <button> <button> ... [start=K]` |
| constant | `none default=N` |

In `split` mode the power axis produces values from `center` upwards and the brake
axis from `center` downwards. While power is above zero (the lower bound of
`power_in`), the brake axis is ignored.

### Buttons

`Blue1`…`Blue28`, `RockerUp`, `RockerDown`, `PadUp`, `PadRight`, `PadDown`,
`PadLeft`, `GearUp`, `GearDown`, `EStopUp`, `EStopDown`, `Alert`, `Sand`,
`Pantograph`, `Bell`, `HornUp`, `HornDown`. `Bit0`…`Bit43` can be used instead of names.

A button source is a joystick button number `1`…`128` or a hat direction
`pov_up` / `pov_down` / `pov_left` / `pov_right`. An `N.` prefix selects the device
slot (`1.5`, `1.A3`).

### Utilities

- `jstest.exe` — list HID joysticks; `jstest.exe <number>` — live axis values
  and pressed buttons.
- `rdtest.exe <PieHid64.dll> [seconds]` — loads the DLL the same way the game does
  (by ordinals, with the same device checks) and prints decoded RailDriver reports.
  Handy for checking settings without launching TSW.
- `PieHid64.log` next to the DLL — device connections and errors in `PieHid64.ini`.

## Building

Built with the mingw-w64 cross-compiler on Linux or WSL:

```
sudo apt install gcc-mingw-w64-x86-64 make
make          # build/PieHid64.dll, jstest.exe, rdtest.exe, PieHid64.ini
make test     # unit tests for config parsing and report building (native gcc)
```

Release: `git tag v1.0 && git push origin v1.0`. GitHub Actions
(`.github/workflows/release.yml`) runs the tests, builds the archive and publishes it to Releases.

## How it works

- `TrainSimWorld.exe` loads `PIEHID64.DLL` via delay-load and imports 11 functions
  **by ordinal**, not by name. The replacement exports all 22 functions of the original
  with the same ordinals (`src/piehid64.def`); signatures follow `PieHid64.h` from the
  [PI Engineering SDK](https://github.com/piengineering/PI-Engineering-SDK).
- `EnumeratePIE` reports a single device: VID `05F3`, PID `00D2`, usage page `0xC`.
  The game accepts a RailDriver only if `UP == 0xC`, `GetWriteLength() == 9`
  and `PID == 0xD2` (found by disassembling `TrainSimWorld.exe`).
- After `SetupInterfaceEx` a background thread reads joystick HID reports via `hid.dll`
  (`HidP_GetData`, axes are numbered in descriptor order) at `PollHz`,
  builds a 15-byte RailDriver report and calls the game's callback when the report changes.
- Report: byte 0 — report ID, 1…7 — Reverser, Throttle, AutoBrake, IndBrake, BailOff,
  Wiper, Lights (0…255), 8…13 — button bits (numbering as in JMRI `RailDriver.py`).
- `WriteData` (output to the RailDriver LED speedometer) is accepted and ignored.

Layout:

```
src/shim.c        PieHid64.dll exports, polling thread, settings loading, log
src/piehid64.def  export table with the original's ordinals
src/joy.c         HID joystick reading (hid.dll, setupapi)
src/mapper.c      PieHid64.ini parsing and RailDriver report building (no Windows API)
tools/jstest.c    joystick viewer
tools/rdtest.c    loads the DLL "like the game" and prints reports
tests/            mapper unit tests
```

## Limitations

- Up to 16 axes and 128 buttons per HID collection, up to 4 devices.
- The `RockerUp`/`RockerDown`/`Pad*` directions are taken from JMRI and have not been
  verified on a real RailDriver.
- LED speedometer output is not supported.
- The game gets updated — the DLL may need to be copied again; if DTG changes the
  device checks or the set of imports, the code will need updating.
