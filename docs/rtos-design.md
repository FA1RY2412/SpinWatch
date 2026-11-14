# SpinWatch на FreeRTOS

STM32C031C6, Cortex-M0+, HSI48 48 MHz. Ubuntu 24.04, Docker, STM32 HAL, Wokwi.
Ядро FreeRTOS-Kernel V11.1.0, commit `dbf70559b27d39c1fdb68dfb9a32140b6a6777a0`;
офіційний GCC/ARM_CM0, MPU вимкнений. Порт використовує PRIMASK, а не BASEPRI;
налаштування ARM_CM4F, FPU, DWT та NVIC grouping з прикладу методички сюди не переносяться.

## Задачі та володіння

| Задача | Пріоритет | Запуск | Стек, байтів | Підстава |
|---|---:|---|---:|---|
| control | 3 | notification від EXTI або timeout 1 tick | 704 | Debounce 30 ms і FR-05 ≤50 ms після підтвердження; IMU 10 ms, gap >20 ms, stale >50 ms |
| console | 2 | `xTaskDelayUntil`, 1 tick | 896 | RX parser, короткий status ≤100 ms; незмінний snapshot і порційний export |
| writer | 1 | Черга 4 копій Episode, один SD-крок і delay 1 tick | 576 | SD має незалежну SPI-шину; його read/busy не повинні утримувати Watch |
| idle | 0 | Ядро | 256 | Вільний час; без WFI, з огляду на задокументовану межу моделі |

Control зберігає прив'язаний до HAL ms розклад IMU 10 ms й ADC 50 ms. Прострочені
релізи не наздоганяються читаннями без нових даних. При 100 Hz один tick становить
10 ms; порівняльний дослід змінює тільки tick rate. Період опитування кнопки має
квантування тіку, EXTI додатково будить control. Сигнал notification не замінює
перевірки стабільного рівня й не рахує брязкіт як окремі натискання.

Прикладні `Watch`, `GyroZ`, CRC/data+commit/readback та SD SPI залишено від власної
ЛР3. `rtos_runtime.c` повторно використовує її командний і телеметричний шар та
експорт. Початковий `runtime.c` зберігає host regression tests; точна виміряна
прошивка ЛР3 відтворюється зі frozen archive у Lab04/Work, оскільки тега `lab3` немає.

`state_mutex` з успадкуванням пріоритету захищає Watch, I2C/ADC і стан команд між
control та console. Start/selftest залишаються синхронними та можуть затримати
control на реальний час перевірки пристрою; це вимірюється, а не приховується.
Writer ніколи не захоплює цей mutex під час SD-транзакції. Він одноосібно володіє
EpisodeLog, 512-байтовим сектором і SPI. З control/console передається копія Episode
через bounded queue; enqueue без блокування, відмова збільшує `queue_lost` і
робить сесію недостовірною. Черга самого журналу з ЛР3 й CRC-формат збережені.
У поточному кандидаті доступ до регістрів одного SPI-байта захищено PRIMASK;
між байтами сектор залишається витіснюваним. Очікування прапорця має скінченний
ліміт 4096 ітерацій: HAL timeout не може працювати при вимкнених IRQ.
Додатково використано початкову драйверну паузу 120 мкс через локальні
дельти SysTick VAL, незалежно від квантування статистики. Захист байта сам
по собі не встановлює усунення відмови S3. У повному S3
залишилася зупинка обробки; її точну причину не встановлено.

`output_mutex` серіалізує цілий рядок integer formatter. Порядок блокувань:
state → output; writer використовує тільки output. UART RX ISR та SPSC-буфер
залишаються від ЛР3. TX має дві смуги по 1024 байти замість однієї на 2048:
відповіді та bulk export. Пріоритет відповіді застосовується тільки на межі
рядків, тому byte-stream не розриває `episode` або `status` посередині. Окремий
8-байтовий staged span належить HAL до TxCplt. Зовнішній free-space є мінімумом
вільних місць двох смуг; наявні guards 384/512 байтів лишаються консервативними.
При переповненні відкидається решта пошкодженого рядка; втрачений newline
відновлюється окремим delimiter, коли ISR звільнить місце. Це не приховує
втрату: overflow лічильник і недостовірність сесії зберігаються.
Саме цей механізм перевіряє H2 про коротку відповідь під час експорту.
ISR EXTI викликає лише FromISR notification з
`portYIELD_FROM_ISR`; UART ISR не форматує рядків і не блокується.
Додані команди `tasks` та `cost`; старі рядки `status`, `CMD`, `STAT`, `PERIOD`,
`LOAD`, `STORE`, `episode`, `session`, `BTN` зберігають формат. `CMD done_us` —
постановка відповіді в TX; кінець status вимірюється незалежно на дроті VCD.

## Час і пам'ять

SysTick належить ядру: 1000 Hz у production, 100 Hz у контрольній збірці.
HAL використовує TIM3, PSC=47, ARR=999, update IRQ кожну 1 ms. Старий
`board_micros` лишається HAL ms ×1000 для сумісності метрик; це квантування,
а не мікросекундна точність. `rtos_clock_us` також читає атомарне HAL ms ×1000.
Поєднання HAL ms, CNT та UIF у першому власному probe дало від'ємну дельту й
unsigned максимум 4294966376 мкс; цей вимір збережено і не використано як
вартість тіку. Дрібні інтервали визначаються незалежним native GPIO/VCD.
Нуль у внутрішньому лічильнику не означає нульових витрат ОС.

Heap_4 — 3456 байтів у bss; об'єкти створюються тільки на старті. C malloc не
використовується. Вилучено непотрібний stdio `setvbuf`, integer UART formatter
збережено. MSP зарезервовано 768 байтів, C heap 0; остаточну достатність
визначають HWM після S3 та S2, а не linker size. Ядро має ASSERT, malloc-failed,
stack-overflow checking=2 та fatal diagnostics; Task/ISR stacks окремі.

LTO застосовано до C-коду; unmodified naked port/portasm компілюються без LTO,
щоб асемблерні переходи й literal pools залишалися локальними.

`tasks` друкує gross runtime, stack HWM кожної задачі, heap current/minimum,
switch count, tick costs, task notify та EXTI-to-task costs. Внутрішній nested IRQ
accounting має роздільність 1 мс; TIM3 не приписується власне збільшення HAL
epoch. `runtime_us` — gross; `irq_us` — квантована оцінка; `pure_us` — їхня
арифметична різниця, а не точний інструкційний час. Active load з цього джерела
також є квантованою оцінкою. PB2 незалежно фіксує об'єднання non-idle та IRQ;
за його duty визначається модельне завантаження в cost-trace стенді. Витрати
спостереження входять до виміряного коду; hardware entry/exit поза GPIO-мітками
окремо не вимірюються.
Звіт tasks формується поза state mutex. PB6 охоплює C handler SysTick, PB7 —
notification або EXTI-to-task до першого control коду; hardware exception
entry/exit не входять до внутрішнього C-handler виміру.
Trace PB0/PB1 кодує 0 control,
1 console, 2 writer, 3 idle; це незалежний модельний запис витіснення.
BSRR set/reset маски не перетинаються: початковий варіант давав нульові імпульси
в моделі. Збережений виправлений VCD містить усі чотири ідентичності.

## Установлений негативний результат S3

У `Lab04/Work/runs/rtos-short-settle03` UART зупинився на 133248 мс МК.
Колектор не підтвердив повний потрібний інтервал; 23 експорти завершилися,
а виміряні 24 status-відповіді не покривають 80 запитів. Їхній максимум
30,100625 мс не робить FR-09 виконаною: пізніші запити залишилися без відповіді.
Носій після Stop містить 128 CRC-коректних записів до seq212, без невалідних
непорожніх слотів. Це окремий позитивний факт журналу, не доказ живості програми.
Input/raw/VCD/media: `Lab04/Work/runs/rtos-short-settle03`. Ця відмова
стосується дослідженої конфігурації під S3; точну причину не локалізовано.

## Перевірки

Власний fixture `tools/lab4/spin-fixture.chip.c` задає гіроскоп Z, фізичний модельний
PA1, ADC DAC, NACK, затиск SDA і CS-gate SD за часом Wokwi. Він задає тестові входи, а не реалізує драйвер продукту. Висновки про
журнал стосуються секторного протоколу; внутрішній FTL не моделюється.
Raw UART, native VCD, input manifests та окремі writable SD зберігаються у
Lab04/Work/runs.

Шість OS-specific дослідів: mutex/binary inversion 30 разів; фактичний stack frame
384 B при резерві 256 B з checking on/off; starvation 30×50 ms; queue 4 при
producer burst100, consumer delay10 ms і sender timeout5 ms (30 повторів);
heap512 із невдалим створенням об'єктів; S3 при 1000/100 Hz. Це окремі
діагностичні ELF, не результати production. Після всіх коротких перевірок
freeze ELF; репетиції collector 240000 ms і фінальні S2 ≥3600000 ms MCU.
В inversion низька задача реально записує SD scratch sector4096 і очікує ready,
висока читає його з перевіркою pattern; журнал32..287 не використовується
як scratch. Середня задача займає CPU30ms. Для кожного повтору зберігаються
wait_us, inherited_priority, spi_us, write_ok та readback_ok.

## Парне порівняння 14.11.2026

Порівняльна bare-metal версія використовує Watch/SD/HAL/SysTick власної ЛР3,
-Os/LTO, без невикористаного setvbuf, із незалежним PB0 foreground/IRQ union.
TIM3 CNT не використовується як fine-clock: програмні counters мають крок 1 мс,
точні інтервали отримано GPIO/native VCD.

ELF super loop: `929a446a32fc6502f901000e2887f1605fe8d0f20cd4a7917cc12ee5e34a17b5`.
ELF FreeRTOS: `4535b9aa8bf816ff7d743742acd3a486280a30c4de37f1a8cacf0734dfd7f626`.
Первинний виміряний ELF ЛР3: `40775a5011b28b844532b37fd8d3eb86dd29c1c6db43cb20c7c6b534837047b1`.
Повний source manifest і відтворювана збірка: Lab04/Work/frozen-source-20261114.

Обидва S2 на одному стенді 14.11.2026: 3603970/3603978 мс MCU, один boot,
без logged faults, 60 durable записів кожна версія. Native SD 128 valid/0 invalid.
Спільне native-вікно 5..3605 с: IMU max 25.712725/17.092650 мс, p99
10.065050/13.510700 мс, gaps >20 мс 60/0. Фінальні PERIOD missed 61/2
кумулятивні, включають startup/calibration. Програмний runtime має крок 1 мс;
арифметична gross-minus-IRQ оцінка не є чистим instruction time.

S2 HWM free/reserve: control376/704, console428/896, writer340/576,
idle172/256 Б; heap208/3456, MSP460/768 Б. Це не worst-case повного S3.
S3 не завершено: FR-02,05,09,10,14 залишаються failed. OS-COST має лише
9/30 ISR-подій; OS-TICK не має повного парного S3. Фізичні FTL/brownout
не моделюються, closest host/native checks наведено окремо.

Таблиці, всі шість OS experiments, метод та гіпотези: [comparison.md](comparison.md).
