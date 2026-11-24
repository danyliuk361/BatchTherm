# BatchTherm — архітектура ЛР4

Та сама PRD v1: температурні фази партії, BMP180/I²C, NTC/ADC, контакт PB0, raw SD v1 CRC/seal. Кришка має власну найвищу задачу. Прикладний автомат змінює лише control; BMP передає копію кадру, а SD передає копію durable record. Журнал серіалізований одним власником. UART TX серіалізований чергою готових рядків, RX ISR лишає байти й LF timestamp у попередньому SPSC кільці та будить control. ACK start/abort лишається після COMMIT.

| Задача | Пріоритет | Активація | Стартовий стек, B | Підстава |
|---|---:|---|---:|---|
| lid | 4 | absolute delay-until 5 ms | 384 | FR-05, ізоляція від TX/SD/I²C |
| control | 3 | notify RX/lid/BMP/durable; timeout 1 tick | 1152 | Єдиний власник партії, NTC100 ms, CLI, timers/heart |
| tx | 2 | queue receive, UART115200 | 512 | Упорядкований wire output, без блокувального TX в lid |
| bmp | 1 | delay-until200 ms, conversion blocks | 704 | Повільна I²C не повинна витісняти кришку |
| sd | 1 | stream step, delay коли немає роботи | 960 | Один власник носія, append пріоритетніший за export |
| IDLE | 0 | kernel | 256 | Вимір простою без WFI (відоме обмеження моделі) |

Це стартові розміри, не висновок про достатність. Після S3 перевіряються high-water і MSP. Задачі та черги статичні; heap_4 окремо вимірюється і перевіряється навмисною невдалою динамічною алокацією. Короткі PRIMASK critical sections лише для спільних індексів/копій, ніколи для повільного SPI/I²C/UART. Mailbox і durable queue мають визначених producer/consumer; TX queue серіалізує рядки кількох задач. Timeout і counters видимі.

MSP у RTOS зарезервовано1536 B замість2048 B ЛР3: прикладна робота перейшла на окремі стеки задач. Це корекція підтвердженого linker overflow на200 B після реального ввімкнення heap_4. У S1 поточного ELF MSP painting показав680 B із1536 B; це не приписується недоступному повному S3. heap_4 ініціалізується однією startup allocation/free, щоб lazy zero не видати за весь вільний heap; цю реальну алокацію враховує min-free. RAM/FLASH порівнюються з урахуванням різних резервів і LTO RTOS; baseline ELF залишається побайтно незмінним.

FreeRTOS-Kernel V11.1.0, commit dbf70559b27d39c1fdb68dfb9a32140b6a6777a0, official GCC/ARM_CM0, no MPU/FPU. C031 — ARMv6-M: немає DWT/BASEPRI/CM4 priority grouping. Порт використовує PRIMASK. PendSV/SysTick найнижчі; UART IRQ1 викликає тільки FromISR. SysTick фізично1000Hz зберігає HAL1ms; kernel tick1000/100Hz через дільник. Після окремої причинної перевірки RTOS CLOCK використовує atomicHALms*1000, resolution1000us, без sharedmutableTIM3 extension; це не усунуло nativeCode failure S3. Baseline TIM31MHz лишається незмінною у своєму точному ELF. Fine notification/context/tick timing визначається independentnativeVCD. Нулі coarseISR/tick/latency не означають нульової ціни; coarseCPU attribution приблизна. Kernel tick gate — виклик ядра всередині ISR, не повна ціна входу/виходу. Фізична1kHz HAL ISR лишається в обох частотних варіантах. У100Hz варіанті5ms не подається як досяжний одиничний RTOS tick interval.

Механізми: UART ISR→notification(control); lid→sticky trip+notification(control); BMP→1-item copied mailbox; SD→durable copied queue; tasks→4-row TX queue. Публічні старі MET/TOTAL/COUNTS та команди зберігаються; TASK/HEAP/OS/TRACE є додатковими. Wall-time обгортки включають витіснення/очікування; trace CPU accounting відокремлює виконання та ISR, не підсумовує їх двічі. Точні резерви, max delays і ціна ядра встановлюються власними вимірами.

13.11 native S1 попереднього ELFf8d04c…59f8: після первинного stack-overflow перерозподілено192B з control/BMP у SD. Запас control360/BMP368/SD224/tx152/lid236/idle176B, MSP680B; сумарні стеки3968B, RAM11984B/12288, FLASH32384B/32768. Новий HAL-clock candidate01bcc631…f05f: RAM11968B/FLASH32596B, S1 від14.11 дав запаси lid244/control360/tx160/BMP368/SD200/idle176B, MSP680B. Старі measured high-water автоматично не переносяться на інший ELF. Повної серії RTOS S3 не отримано: UART/MCU-прогрес припинявся, а процес симулятора завершувався без отриманого FATAL. Цей результат обмежено дослідженою конфігурацією.

S2 від15.11.2026: базовий frozenELF91b42… пройшов3603000MCUms,30DONE/120CRC. RTOS01bcc… отримав380000ms вимірюваного префікса,3DONE/14UARTCOMMIT, потім hostCodePID80177 завершився EXC_BREAKPOINT/SIGTRAP на Chrome_IOThread. NativeVCD/writeback цього запуску не отримано; годинна RTOSстабільність не встановлена. Це встановлений hostcrash, а не доказ MCUHardFault.

Перевірка 24.11.2026 повторила той самий RTOS ELF у новому процесі VS Code. Вимірюваний префікс 260 000 мс завершився SIGTRAP у Chrome_IOThread. [Параметри і журнал](metrics/lab4/mac-20261124-rtos-pilot.json).

Перерозподіл стека SD, ініціалізація heap_4 через контрольовану алокацію та збірка порту ARM_CM0 без LTO відтворюються з коміту `84600243503923bc56798262d39fea81335e5b3a`. Результати повторного вимірювання наведено в [порівнянні](comparison.md).
