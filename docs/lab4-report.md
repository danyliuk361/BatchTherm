# ЛР4 BatchTherm: метод і дані

[Український звіт PDF](../Reports/ІО-36_Вадим_Данилюк_Лабораторна_робота_4.pdf), [порівняння](comparison.md), [архітектура](rtos-design.md).

Виміряний Lab3 ELF SHA-256: `91b42eea234e59243f39c5b5d0fd25c30985f1ef102d2bd078ce653006308403`; RTOS: `01bcc6310f80abc3a9184b43ff7dffbb21440d3be394aa94c7be40208880f05f`. ELF/HEX/BIN, buildable джерела, identity та SHA256SUMS: [Lab3](evidence/lab4/lab3/identity.json), [RTOS](evidence/lab4/rtos/identity.json). Повторні збірки відтворили всі три файли побайтно з відповідним Build ID і шляхом `/workspace`.

[Manifest усіх запусків](evidence/lab4/measurements-manifest.json) і [raw archive](evidence/lab4/measurements.tar.gz) зберігають успішні та невдалі сценарії, UART, native VCD, SD до/після, вхідні події й technical scenario.json. Окремі виміряні діагностичні ELF/HEX/BIN збережено за SHA у `docs/evidence/lab4/binaries`. Відсутній capture не замінено попереднім. Історичні діагностичні джерела збережені разом з оригінальними даними досліду; поточна збірка не успадковує їхні виміри автоматично.

Збірка RTOS: `make build BUILD_DIR=build/lab4-hal-clock BUILD_ID=bt4-hal-clock`; host-тести: `make test`. `wokwi.toml` запускає збережені виміряні RTOS ELF/HEX. Перед демонстрацією створіть `local/demo` і `sim/lab4-demo`. Скопіюйте `docs/inputs/sd-demo.img` у `sim/lab4-demo/sd-lab4-demo.img`. VCD демонстрації записується в `local/demo/recording.vcd`. Розводка — [pinout.md](pinout.md).

UART 115200 8N1 та native VCD 1 ns є незалежними каналами. Baseline використовує TIM3 1 MHz, RTOS — HAL clock 1 ms; DWT/FPU/BASEPRI не застосовано. Wire latency вимірюється від LF stop до першого ACK bit та останнього stop bit; внутрішній lat_us закінчується раніше. RTOS CPU оцінено за task/IRQ GPIO residence з названими межами непозначеного kernel/wrapper часу. Перекривні MET wall-інтервали не підсумовуються як CPU.

S1 має по 599 ADC-інтервалів і 299 BMP-груп, SCL gap >80 ms. Baseline S3 має 36 відкриттів кришки, 35 під SD та 2018 status. Шість OS-дослідів використовують окремі діагностичні конфігурації; повне tick 100/1000 Hz S3-порівняння обмежене втратою прогресу. Усі відсутні значення лишаються невстановленими.

S2: однакова порожня 2 MiB SD, mode2 температурний стимул із періодом 120 s, start кожні 120 s незалежно від DONE, status кожні 10 s. ELF і fixture SHA зафіксовано кожним сценарієм. Baseline65 валідований за 3603000 MCU ms; RTOS66 має лише 380000 ms вимірювання до host trap. Native ADC baseline S2 обмежено однаковим 3600-s вікном, пізніший хвіст VCD виключено. Неперервність підтверджує послідовність HEART із мітками MCU.

[Пілот від 24.11.2026](metrics/lab4/mac-20261124-rtos-pilot.json) повторив вхідні дані FreeRTOS у свіжому процесі VS Code 1.146.0. Вимірювання тривало 260 000 мс MCU. UART підтвердив два DONE і десять COMMIT. SIGTRAP у Chrome_IOThread перервав прогрес. VCD відсутній, SD-образ на диску збігається з початковим. Годинної парної серії немає.

У двох окремих запусках у Windows на початково порожній SD суперцикл за 122 010 мс передав 1091/1091 відповідей status (максимум 41,819 мс). У FreeRTOS останні фронти ADC і TX передували першому status, декодованому на RX. На 946 запитів після цього фронтів відповіді не було. В іншому запуску FreeRTOS зберігся префікс 295 000 мс без змін образу SD. [Траси та входи](evidence/lab4/windows-20261124/scenarios.zip) · [Підсумок](evidence/lab4/windows-20261124/window-result.json).
