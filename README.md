# BatchTherm

Данилюк Вадим Ігорович, ІО-36. Реєстратор температурного циклу партії. Nucleo-C031C6, Ubuntu 24.04, Docker, STM32 HAL, Wokwi.

## ЛР4 — FreeRTOS і порівняння

FreeRTOS-Kernel 11.1.0, офіційний GCC/ARM_CM0, C031C6/48 MHz. [Задачі та взаємодія](docs/rtos-design.md). Збережено фазовий температурний цикл, BMP180/I²C, NTC/ADC, кришку/GPIO та журнал SD. Парні короткі вимірювання показали кращий період ADC у S1, більший час сканування SD й перевищення стартового дедлайну при затриманому BMP. Навантажений RTOS S3 припиняв прогрес; причина не встановлена. Суперцикл пройшов 3 603 000 мс MCU, 30 DONE/120 CRC. RTOS S2 перервано після 380 000 мс MCU через SIGTRAP процесу симулятора. Повтор у свіжому процесі з тими самими входами обірвався після 260 000 мс. Годинна стабільність RTOS не підтверджена. [Кількісне порівняння](docs/comparison.md), [дані й метод](docs/lab4-report.md).
```sh
make build BUILD_DIR=build/lab4-hal-clock BUILD_ID=bt4-hal-clock
make test
mkdir -p local/demo sim/lab4-demo
cp docs/inputs/sd-demo.img sim/lab4-demo/sd-lab4-demo.img
```

Варіант 100 Hz та навмисні OS-відмови є окремими діагностичними збірками. Поточний виміряний RTOS ELF має SHA-256 `01bcc6310f80abc3a9184b43ff7dffbb21440d3be394aa94c7be40208880f05f`. Його CLOCK має роздільність 1 мс; короткі затримки ОС перевіряються незалежним VCD. Для кожного досліду використовуються власні копії SD-образу та файлів захоплення.

## Відтворювана виміряна ЛР3

Наведені нижче команди стосуються джерел `refs/tags/lab3^{commit}` або незмінного архіву виміряної версії. У гілці ЛР4 `make build` за замовчуванням збирає RTOS. Для точного відтворення ЛР3 використовуйте [архів виміряних джерел](docs/evidence/lab4/lab3/source.tar.gz). Збірка з указаним Build ID дає ті самі ELF, HEX і BIN.

З кореня BatchTherm, у збереженому buildable дереві виміряної ЛР3:

```sh
mkdir -p /tmp/batchtherm-lab3-source
tar -xzf docs/evidence/lab4/lab3/source.tar.gz -C /tmp/batchtherm-lab3-source
cd /tmp/batchtherm-lab3-source
make build BUILD_DIR=build/clock BUILD_ID=f6b5827-0ba44211a1db
make test
shasum -a 256 firmware/build/clock/firmware.{elf,hex,bin}
```

Для повторення вимірів звірити хеші з [ідентифікатором виміряної прошивки](docs/evidence/lab3/identity.json). Конфігурація ЛР3 збережена у тегу й локальній baseline; поточний звичайний `wokwi.toml` належить ЛР4. Для чистої демонстрації SD використовувати копію порожнього образу; підтверджені журнали не монтувати на запис.

## Входи і команди

BMP180/I²C — температура середовища; NTC/ADC — температура зразка; контакт/GPIO — кришка. У Wokwi зафіксована синя кнопка означає CLOSED, а температури моделей незалежні. PA5 світиться у SOAK. UART 115200 8N1: `profile`, `start`, `abort`, `status`, `export`. Одиниці профілю й температури — 0,1 °C, час витримки в команді profile — секунди. `measure` і `stats` керують статистичним вікном; `nack`/`recover` — діагностика BMP. Прийняті start/abort підтверджуються після запису в журнал.

[PRD](docs/PRD.md), [задачі ЛР3](docs/lab3-tasks.md), [розводка](docs/pinout.md), [звіт і дані](docs/lab3-report.md), [базова лінія ЛР4](docs/baseline-lab4.md), [обмеження](docs/limitations.md). Історичний S2 ЛР3 від 09.11.2026: один запуск 3 602 000 мс MCU, 30 партій і 120 підтверджених CRC-записів. Кришка реагувала до 89,466 мс у S3, але 5-мс релізи пропускалися; стійкий ACK abort досяг 1734,645 мс при межі 150 мс. Сценарії, вердикти й сирі дані збережено з виміряною збіркою. FreeRTOS належить ЛР4.

Історична ревізія `lab2` містить bring-up сенсорів і scratch-sector SD; її команди та [архітектура ЛР2](docs/architecture.md) описують саме ту версію. Попередні виміри збережені в `docs/metrics/lab1` і `docs/metrics/lab2`.


## Звіти та виміряна прошивка

- [ЛР3: фінальний звіт](Reports/ІО-36_Вадим_Данилюк_Лабораторна_робота_3.pdf)
- [ЛР4: фінальний звіт](Reports/ІО-36_Вадим_Данилюк_Лабораторна_робота_4.pdf)
- ЛР4, збірка `bt4-hal-clock` для вимірювань: [ELF](docs/firmware/lab4/firmware.elf), [HEX](docs/firmware/lab4/firmware.hex), [конфігурація Wokwi](wokwi.toml).
