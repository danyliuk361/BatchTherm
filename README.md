# BatchTherm
Температурний реєстратор для Nucleo-C031C6 вимірює температуру зразка через NTC і температуру середовища через BMP180. Після перевірки кришки та датчиків він реєструє нагрівання, витримку й охолодження партії. Журнал на microSD містить CRC для кожного запису. UART працює на 115200 8N1.

## Збірка й тести
З кореня проєкту виконати:

```sh
make test
make build BUILD_DIR=build/qp-final BUILD_ID=bt5-recorder
docker run --rm -v "$PWD:/workspace" -w /workspace batchtherm-build:lab3 sh tools/test_port.sh
```

ARM ELF, HEX, BIN і map з'являються у `firmware/build/qp-final/`. Для окремого досліду частоти передати `BT_TICK_HZ=200 BUILD_DIR=build/qp200`. Wokwi завантажує виміряні ELF і HEX із `docs/firmware/lab5`. Під час демонстрації симулятор змінює карту `sim/batch-demo.img` і записує сигнали до `local/demo/recording.vcd`.

## Виконання
У `firmware/App/recorder.c` визначено п'ять активних об'єктів. Lid стежить за контактом кришки, Ambient керує BMP180, Batch керує NTC та циклом партії, Journal володіє SD, Console керує передачею UART. Команди `status`, `start`, `abort`, `profile`, `profile 600 20 10 350`, `export`, `nack`, `recover`, `measure`, `stats`, `STACK`, `TASKS` та `QSTAT` закінчуються LF. Параметри профілю — ціль, півширина коридору, тривалість у секундах і температура охолодження. Температури подано в десятих градуса Цельсія. Підтвердження прийнятої команди start або abort формується після підтвердження журналом запису.

Використано FreeRTOS Kernel 11.1.0 (`dbf70559b27d39c1fdb68dfb9a32140b6a6777a0`, MIT) та QP/C v8.1.6 (`1a078e8ff21e36ab7c3a2b98a09e43712f18ec9e`, GPL-3.0-or-later або комерційна ліцензія Quantum Leaps). Текст умов QP/C розміщено у `firmware/Middlewares/qpc/LICENSE.txt`. Вихідний код порту та ядра наявний у дереві проєкту.

[Звіт і перевірені сценарії](docs/lab5-report.md) · [Порівняння трьох прошивок](docs/comparison.md) · [Стани й події](docs/qp-design.md)
