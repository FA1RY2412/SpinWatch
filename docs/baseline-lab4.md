# Базова лінія SpinWatch для ЛР4

## Current baseline (29.10.2026)

The plans and older tables below are historical. Tested source `350f98aa`, ELF `27b576ef`: HAL 1 ms quantization, CPU busy unavailable, linker flash 28368/32768 B and RAM 10104/12288 B including reserves. S1: 6139 IMU samples, 0 missed. S2: one hour, 58/60 attempts, 101 missed, END_STALE after journal. S3: 70 episodes, 30 BTN responses in 30 completed exports, 130 missed; VCD captured only 5 ACK. UART failed to respond after a four-command burst until restart. Raw files and hashes: `../../../Lab03/Work/gui-visit4/`. This is not full FR acceptance or hardware WCET. Old TIM3 timing was invalid and must not be treated as this baseline.


ЛР4 тут не реалізовано. Базова лінія поки неповна: немає поточних Wokwi S1/S2/S3, runtime stack/heap, нового VCD та виміряного зламу. Повторити треба саме цю методику, частоти й формат епізоду, а не старі захвати ЛР2.

## Умови та сценарії

STM32C031C6, HSI48, 48 MHz; TIM3 1 MHz; USART2 115200 8N1; SPI1 PB3/PB4/PB5 AF0, PA8 CS, 375 kHz init/3 MHz normal; окрема raw microSD. PA0 limit=0, MPU rotationZ=0 перед калібровкою, button PA1 з bounce. Код/схема/образ перед кожним запуском мають власний SHA manifest. Середовище Ubuntu 24.04, Docker, STM32 HAL, Wokwi.

```sh
python3 tools/prepare_lab3.py --manifest docs/metrics/lab3/run-01-inputs.json
python3 tools/make_lab3_scenarios.py
```

Сценарії tools/scenarios є YAML 1.2 у JSON-записі. Вони підготовлені за документованим API Wokwi CLI, але ще не запускались. CLI потребує вже наявного CI token; trial не активується. За відсутності token виконати ті самі дії в дозволеному інтерактивному слоті та зберегти реальний порядок подій. Порт RFC2217 цього проєкту 4593, перед стартом перевірити його вільність.

| Сценарій | Точна послідовність | Критерій |
|---|---|---|
| S1-idle-60s | Після boot stats reset, 60000 мс без start/подій, stats і store | ≥1000 IMU запусків, n/min/avg/max, джитер, load, stack/heap |
| S2-nominal-hour | Нерухома калібровка; 60 хвилин, один імпульс +100/−150 °/с 120 мс на хвилину, решта нуль; status кожні 10 хв | Безперервно ≥3600000 мс після observing, цілі CRC, незростаючий heap, gaps/перезаписи видимі |
| S3-export-30-buttons | Спершу 70 епізодів 60 мс high/100 мс zero. 30 export, затримка 1..69 мс із seed=20261028, натискання 70 мс, status, release, 1400 мс відпочинку | 30 входів і реакцій у фактичному VCD; найбільші FR-05/09 затримки; всі задачі паралельно |
| UART-boundary | Послідовні bursts status: 1/2/4/8/16/32/64/128 без пауз усередині burst, між ступенями 3 с і stats | Перший ступінь з порушенням FR-09 або overflow; не лише середній час |
| Відмова IMU | Під час observing утримати SDA низькою або розірвати штатне з'єднання; після відновлення selftest і start | Справжній timeout/відмова штатної адреси; не підміняти imuaddr діагностикою |
| Відмова SD | Під час запису від'єднати CS/DO у моделі, зафіксувати error/END_STORE; після повернення store retry, start | Відсутність false durable; queued losses явно повідомлені |
| Старт/restart | Незмінний образ, reset лише MCU за можливості. BOOT ADC/IMU ms, store і journal до/після | CRC+sequence збережено; RAM session history очищена |
| Обрив запису | Зберегти образ до запуску. Перервати MCU/живлення у фазах data/busy/commit, зберегти отриманий образ, restart і CRC parser | Старі валідні записи читаються, torn не підтверджуються. Stop Wokwi є лише модельним перериванням, не фізичним brownout |

Одна година S2 визначається часом моделі/MCU, не тривалістю відкритого вікна. Повний високочастотний VCD на годину не потрібен; зберегти короткі вікна на початку/кінці й під час довгих операцій, UART та образ до/після. Якщо буфер аналізатора переповнився, це позначити й повторити окремий короткий захват.

## Зафіксовані значення

| Метрика | Значення зараз | Джерело |
|---|---:|---|
| Flash | 28536/32768 B | Новий ELF b365c755, post-pilot-memory.json |
| Статична RAM | 7552/12288 B | .data + .bss без резервів |
| Heap / MSP резерв | 512 / 2048 B | linker script |
| Найбільший GCC frame | 272 B | bus_write.su |
| Повна статична глибина | Верхня межа невідома | newlib/callback/IRQ потребують додаткового аналізу |
| S1/S2/S3 час задач, loop, джитер | Не виміряно | Очікуються нові UART/VCD |
| Затримки, missed, CPU busy | Не виміряно | Очікуються нові UART/VCD |
| Runtime stack і heap peak | Не виміряно | Команда stats на MCU/Wokwi |

Гіпотези H1..H6 та витрати RTOS наведено в limitations.md. Той самий TIM3, probes, MCU timestamps, CRC-формат і scripts залишити для порівняння. Протокол UART є частиною впливу вимірювань і також має лишитися однаковим. Не переносити host clock values до таблиці MCU-метрик.

Перший pilot ELF c747d07d негативний і збережений окремо. Новий Clock16 та integer formatter ще не перевірені в Wokwi. Не змішувати їхні майбутні результати зі старими STAT.
