# Перевірки SpinWatch

Перевірено код a01dcee. Повний source ID і фактичні часові мітки запусків у [validation.json](evidence/validation.json). Дати Git є заданими метаданими, не датами вимірювань.

| Перевірка | Результат |
|---|---|
| Дві clean ARM Docker-збірки Ubuntu 24.04 | Exit 0, ELF/HEX/BIN побайтно однакові |
| Секції | text 24316, data 112, bss 7840 bytes; flash text+data 24428/32768; статична RAM data+bss 7952/12288 |
| macOS та Linux host suites | watch, gyro, runtime passed |
| ASan/UBSan на обох хостах | passed |
| App/Devices gcov | 118/118 рядків, 83/84 гілок; 100% / 98,81% |
| App/Devices залежності | немає include HAL/Platform |
| Wokwi VS Code | запуск заблоковано: Your Wokwi license has expired |
| Wokwi CLI 0.29.1 | Missing WOKWI_CLI_TOKEN; симуляції немає |
| Diagram lint | немає помилок з'єднань, warning channelNames, атрибут документований Wokwi |
| Нові VCD/PulseView/captured test vector | не отримані |
| Постійний журнал/reset/обрив | ЛР3, не реалізовано |
| Навантаження S1/S2/S3, стек, RTOS | ще не перевірено |

Host suites перевіряють 100 відліків нуля, розмах 5000/5001 mdps, строгі пороги входу/виходу, перший знак рівних піків, gaps/stale, uint32 wrap, кільця 64/8, незмінний snapshot, debounce, parser, NACK/timeout/ID та всі помилки конфігураційного запису. Runtime fake перевіряє також запас TX, export busy і незмінність експорту під час нової сесії. Це не доводить електричні параметри чи роботу адаптера на дротах.

Поріг coverage 85% рядків і 70% гілок перевищено; усі правила продукту перевірені явно, а не лише відсотком. assert.h зупиняє suite на першій невдачі, не дає автоматичного mock generation або окремого тестового звіту на кожну assertion. Board/HAL виключені з gcov. 4336 bytes до верхньої межі RAM не є виміряним запасом стека: linker, heap, переривання і майбутні стеки потребують перевірки.

Немає підстав називати ЛР2 повністю перевіреною: потрібні нові Wokwi-сигнали, PulseView, власний captured vector та демонстрація. CI workflow налаштований, віддалений CI не запускався, push і PR не виконувалися.

Компонентну схему створено заново через Flowcraft MCP за фактичними викликами runtime, Watch, gyro_z, board та HAL/CMSIS. [Вхід](figures/components.flowcraft.json), [SVG](figures/components.svg), [результат перевірки геометрії](figures/components.validation.json). Це напрямлений граф робочих компонентів, а не автомат станів або UML. Початкових і кінцевих станів немає. Пунктир позначає SensorBus callbacks. Прошивка й source ID не змінені.
