# Порівняння SpinWatch: super loop і FreeRTOS

Власні парні вимірювання 14.11.2026: Nucleo-C031C6, 48 MHz,
Ubuntu 24.04, Docker, STM32 HAL, Wokwi VS Code 4.1.0.
USART2 115200 8N1, та сама схема периферії й детермінований fixture.
ELF super loop `929a446a32fc6502f901000e2887f1605fe8d0f20cd4a7917cc12ee5e34a17b5`;
ELF RTOS `4535b9aa8bf816ff7d743742acd3a486280a30c4de37f1a8cacf0734dfd7f626`.
Первинний ELF ЛР3 `40775a50…` відтворено побайтово; порівняльна версія
має -Os/LTO і власні GPIO markers. Повні manifests і джерела: Lab04/Work.

| Метрика / сценарій | Super loop | FreeRTOS | Різниця / межа |
|---|---:|---:|---|
| S1 IMU max, ms |10.070275|11.000250|+0.929975 (+9.2%)|
| S3 IMU max, ms |41.849350|35.661225*|-6.188125 (-14.8%), RTOS S3 неповний|
| S3 gaps >20 ms |236|11*|різні тривалості, не загальна перемога|
| S3 ACK /32 |32|9|23 відсутні реакції RTOS|
| S3 raw→ACK max, ms |34.012150|46.010025*|+11.997875 (+35.3%); включає debounce|
| S3 matched status /80 |80|24*|неповна відповідність RTOS|
| S3 full-wire status max, ms |252.191775|30.100625*|-222.091150 (-88.1%); FR09 failed обох|
| S3 complete export /80 |80|23|RTOS UART-прогрес припинився на133248 MCUms|
| GPIO export span max, ms |550.986500|689.231675*|+138.245175 (+25.1%); не останній stop bit|
| S1 BUSY, % |13.729226|57.644917|+43.915691 в.п.; GPIO non-idle/IRQ union|
| S3 common110..130s BUSY, % |50.020260|95.549217|+45.528957 в.п.; лише спільний префікс|
| First IMU, ms |3101|3413|+312 (+10.1%), включає scan SD|
| Flash, B |20604|28040|+7436 (+36.1%)|
| data+bss, B |7552|11488|+3936 (+52.1%)|
| Linker RAM із резервами, B |10112|12256|+2144 (+21.2%); RTOS slack32 B|
| NLOC App/Devices/Platform |1347|1966|+619 (+46.0%); vendor/HAL/Core виключено|
| Watch / journal states |4 /10|4 /10|однакові прикладні автомати|

Зірочка — лише дані до відмови; вони не доводять виконання повного S3.
Докази: `runs/lab3-short`, `runs/rtos-short-settle03`, `runs/rtos-cost-trace`,
`comparison-additional-metrics.json`, `memory-audit.json`, `complexity-audit.json`
у Lab04/Work. Wire timing і GPIO незалежні від квантованих HAL counters.

## Номінальний годинний S2

| Показник | Super loop | FreeRTOS |
|---|---:|---:|
| Один continuous MCU interval, ms |3603970|3603978|
| Boot / logged faults |1 /0|1 /0|
| Status max gap, ms |1000|1001|
| Native IMU samples у5..3605s |359948|360000|
| Native IMU max /p99, ms |25.712725 /10.065050|17.092650 /13.510700|
| Native gaps >20ms |60|0|
| Cumulative final missed IMU |61|2|
| Selected durable records |60|60|
| Native SD valid /invalid |128 /0|128 /0|
| MSP used /reserve, B |568 /2048|460 /768|
| C heap peak, B |0|0|

Незалежне native-вікно точно5..3605s знаходиться всередині валідованого MCU
інтервалу. Відбір SD: seq>seed103 і часові поля всередині MCU-інтервалу;
seq104..163 вибрані, два пізніші164..165 виключені. Watch→LED displacement
включає затримку виведення, тому не є чистим clock offset. Фінальні missed
кумулятивні разом зі startup/calibration. S2 не покриває відмову full S3.

RTOS S2 runtime gross /gross-minus-IRQ, ms: control887979/873953,
console536234/522609, writer331568/330194, idle1849279/1596674.
HWM free/reserve B:376/704,428/896,340/576,172/256 відповідно;
heap free/min208 із3456, queue loss0, switches13256796.
Active558permille та SL busy1000permille мають квантування1ms і фазовий bias:
це не фізичний instruction time чи доказ 100% CPU. Fine BUSY — лише short VCD.
Докази: `runs/S2-lab3`, `runs/S2-rtos`, обидва `S2.result.json` і
`S2.analysis.json`, `paired-S2-result.json` у Lab04/Work.

## OS costs і шість експериментів

Native tick C-handler:128251 samples, min13.8/mean59.755748/max223.025 us,
включає markers/вкладені IRQ, без hardware entry/exit. Task notify→control:
30 samples,min62.725/mean62.749167/max62.75us, включає API/scheduler/markers,
не чистий asm context switch. ISR input→control лише9/30,max1818us;
недостатня повнота OS-COST, full S3 не завершено.

1. Mutex/binary inversion:30 реальних SD scratch write/readback на режим;
   wait max11/38ms, inherited priority3/1;60 readbacks успішні.
2. Stack256B/frame384B:checking2 дав stack_overflow;checking0 повернувся без
   hook, що не встановлює безпечність.
3. Starvation:30×50ms high busy, low releases0, idle0.
4. Queue4:30×100burst,120accepted,2880nonblockingloss,30timedfail по5ms.
5. Heap512B:malloc_failed під час ініціалізації;production3456B/free208B.
6. Tick100Hz:190000MCUms,32ACK,79/80matchedstatus,max46.276675ms;
  1000Hz full S3 failed. S1 gross idle50.8125%→85.6631%, але повної парної
   S3/fine-cost оцінки немає, OS-TICK failed.

Джерела: `os-experiments-result.json`, `os-cost-result.json` і окремі diagnostic
raw. HAL у diagnostic stands має крок1ms, не fine microsecond precision.

## Гіпотези H1--H6

| Гіпотеза | Вердикт і ціна |
|---|---|
|H1: витіснення writer забезпечить IMU≤20ms|Спростована для S3:partial35.661225ms і втрата живості. S2max17.092650ms,0gaps — інше навантаження. Writer stack576B,queue/scheduler.|
|H2: priority TX забезпечить status≤100ms|Не підтверджена:24/80 replies поприpartial30.100625ms. Дві TX смуги1024B; їхню політику можна застосувати без ОС.|
|H3: незмінний snapshot не стане меншим|Підтверджена для пам'яті:1528B в обох ELF. Mutex/копія, безперервність повного RTOS S3 не доведена.|
|H4: вміститись у C031|Частково:ARM іhourS2 пройшли,flash+7436B/linkerRAM+2144B,slack32B;S3 failed.|
|H5: CRC/cuts збережуться,missed не зростуть|Частково:1025cuts/8192corruptions,complete/torn128/127,по60durableS2;fullS3/missed порівняння не встановлено.|
|H6: усі30+натискань і deadline|Спростована:9/32 RTOS ACK проти32/32 SL;23 відсутні реакції. Notification і stack — додаткові ресурси.|

## Відновлення і вибір

Delayed IMU:перший вимір10018/10022ms,observing11007/11012ms;до готовності
gyro_ok0. Чотири native cold restart complete/torn дали128/127valid з точними
seq і RAM history0/0. Targeted fault/recovery RTOS110003MCUms: NACK/SDA
fault→selftest→observing, SD retry/discarded_pending1→106valid0invalid;
rx5/tx3 і reason4 при UART flood. Native ADC0/2703;full0..4095 mapping host.
Фізичні power-cut/FTL/аналогова точність залишаються environment-limited.

Для поточного C031 перевага super loop у пам'яті, S1 BUSY і завершеному S3;
його FR09 також failed. FreeRTOS покращила номінальний S2 max/gaps та показала
реальне priority inheritance, проте не встановила повну надійність S3.

У strict-count file-scope boolean ISR→foreground flags обох версій один:
rx_overflow. Стани TX-буферів/HAL, cursors, counters і timestamps рахуються
окремо. RTOS додатково має timestamp-sentinel isr_began та notification state
ядра. Перелік: complexity-audit.json, однакове означення для обох версій.
