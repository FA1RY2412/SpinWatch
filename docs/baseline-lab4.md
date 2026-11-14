> Актуальний порівняльний зріз 14.11.2026: власний measured ELF ЛР3 `40775a50…` відтворено побайтово; нова парна версія `929a446a…` і FreeRTOS `4535b9aa…` описані в [comparison.md](comparison.md). Розділи нижче — датовані попередні результати, а не поточні ідентичності.

> **01.11.2026 — актуальний виміряний ELF:** `0b13e09435127b06c02e4ffea7a23e590982a58f51b349f33afa6bb84a29b02a`, source `f4d9524e862ad5d61c84c12f76efef51111f682f0b2739466a2255dc779619ce`. Дані S1/S3, виявлені UART і timing відхилення, обмеження та шляхи raw — [метрики](metrics/lab3/README.md). Старі вимірювання нижче зберігаються як історія, їх не приписувати цьому ELF.

# Базова лінія SpinWatch для ЛР4

## Current baseline (29.10.2026)

The plans and older tables below are historical. Tested source `350f98aa`, ELF `27b576ef`: HAL 1 ms quantization, CPU busy unavailable, linker flash 28368/32768 B and RAM 10104/12288 B including reserves. S1: 6139 IMU samples, 0 missed. S2: one hour, 58/60 attempts, 101 missed, END_STALE after journal. S3: 70 episodes, 30 BTN responses in 30 completed exports, 130 missed; VCD captured only 5 ACK. UART failed to respond after a four-command burst until restart. Raw files and hashes: `../../../Lab03/Work/gui-visit4/`. This is not full FR acceptance or hardware WCET. Old TIM3 timing was invalid and must not be treated as this baseline.


ЛР4 тут не реалізовано. Базова лінія часткова: S1, короткий S3, stack watermark та VCD для поточного ELF отримано; годинний S2, достовірне повне навантаження і інтервали UART на дроті залишаються невиміряними в цьому зрізі. Повторити треба саме цю методику, частоти й формат епізоду, а не старі захвати ЛР2.

## Умови та сценарії

STM32C031C6, HSI48, 48 MHz; TIM3 1 MHz; USART2 115200 8N1; SPI1 PB3/PB4/PB5 AF0, PA8 CS, 375 kHz init/3 MHz normal; окрема raw microSD. PA0 limit=0, MPU rotationZ=0 перед калібровкою, button PA1 з bounce. Код/схема/образ перед кожним запуском мають власний SHA manifest. Середовище Ubuntu 24.04, Docker, STM32 HAL, Wokwi.

```sh
python3 tools/prepare_lab3.py --manifest docs/metrics/lab3/run-01-inputs.json
python3 tools/make_lab3_scenarios.py
```

Сценарії tools/scenarios є YAML 1.2 у JSON-записі. Вони підготовлені за документованим API Wokwi CLI, але ще не запускались. Для CLI потрібен CI token; власні фактичні вимірювання виконано через native Wokwi з raw UART та captures. Порт RFC2217 цього проєкту 4593, перед стартом перевірити його вільність.

| Сценарій | Точна послідовність | Критерій |
|---|---|---|
| S1-idle-60s | Після boot stats reset, 60000 мс без start/подій, stats і store | ≥1000 IMU запусків, n/min/avg/max, джитер, load, stack/heap |
| S2-nominal-hour | Нерухома калібровка; 60 хвилин, один імпульс +100/−150 °/с 120 мс на хвилину, решта нуль; status кожні 10 хв | Безперервно ≥3600000 мс після observing, цілі CRC, незростаючий heap, gaps/перезаписи видимі |
| S3-export-30-buttons | Спершу 70 епізодів 60 мс high/100 мс zero. 30 export, затримка 1..69 мс із seed=20261028, натискання 70 мс, status, release, 1400 мс відпочинку | 30 входів і реакцій у фактичному VCD; найбільші FR-05/09 затримки; всі задачі паралельно |
| UART-boundary | Послідовні bursts status: 1/2/4/8/16/32/64/128 без пауз усередині burst, між ступенями 3 с і stats | Перший ступінь з порушенням FR-09 або overflow; не лише середній час |
| Відмова IMU | Під час observing утримати SDA низькою або розірвати штатне з'єднання; після відновлення selftest і start | Справжній timeout/відмова штатної адреси; не підміняти imuaddr діагностикою |
| Відмова SD | Під час запису від'єднати CS/DO у моделі, зафіксувати error/END_STORE; після повернення store retry, start | Відсутність false durable; queued losses явно повідомлені |
| Старт/restart | Незмінний образ, reset лише MCU за можливості. BOOT ADC/IMU ms, store і journal до/після | CRC+sequence збережено; RAM session history очищена |
| Обрив запису | Зберегти образ до запуску. Перервати MCU/живлення у фазах data/busy/commit, зберегти отриманий образ, restart і CRC parser | Старі валідні записи читаються, torn не підтверджуються. Native image не описує приховані FTL-операції картки при brownout |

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


### Підсумковий вимірювальний зріз 01.11.2026

ELF SHA-256 `009a21d90eb054d1fd92bd6b916da7958ac7fdcd1f0cabdbfed5f5f3809d4411`; source ID `c744be4c3e038c68f9f3925b60ca43f3e02189d6d4711376e5ab748e4b430bfa`. У Wokwi S1: 64 913 мс, 6492 IMU, 0 missed; VCD PA6 6491 фронт, 7,655575–10,288975 мс. S2: 4 066 202 мс неперервно, 68 епізодів, 113 missed IMU, модель I2C-регістрів гіроскопа. S3: 59 завершених експортів, 22 пари PA1–PA7 усередині логічного експорту за VCD; три команди export спотворено. Повтор з RX/TX: 34 експорти без помилки команди, лише 12 пар усередині VCD-вікон. Причину трьох спотворень не локалізовано; 30 незалежних пар в одній серії не досягнуто. CPU busy недоступний, HAL квантований 1 мс; переривання секторного запису в цьому запуску не досліджувалося.

Сирі дані, inputs, VCD, образи носія і методи збережені поза репозиторієм у `../../../Lab03/Work/source-redesign-20261101/new-followup-20261101/rx-fix-20261101/` у `s1-repeat`, `s2`, `s3-repeat`, `s3-rx-diagnostic`. Значення цього ELF не переносяться на старі збірки. Це діагностична базова лінія ЛР4, а не твердження про повне приймання ЛР3.
