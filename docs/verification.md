# Перевірки SpinWatch

Перевірено прошивку a01dcee, source ID 3fdb2a50ad0a8382cff168dc2e420d14cf6f59795ffff89f2fdd8465f6f63b8f. Вона не змінювалася при додаванні інтеграційних доказів. Фактичні часові мітки у [validation.json](evidence/validation.json), повторні host-перевірки у [integration-validation.json](evidence/integration-validation.json). Дати Git є метаданими, не датами вимірювань.

| Перевірка | Результат |
|---|---|
| Дві clean ARM Docker-збірки Ubuntu 24.04 | Exit 0, ELF/HEX/BIN побайтно однакові |
| Секції | text 24316, data 112, bss 7840 bytes; flash text+data 24428/32768; статична RAM data+bss 7952/12288 |
| macOS та Linux host suites | watch, gyro, runtime, capture passed |
| ASan/UBSan на обох хостах | passed |
| App/Devices gcov | 118/118 рядків, 83/84 гілок; 100% / 98,81% |
| App/Devices залежності | немає include HAL/Platform |
| Wokwi VS Code | реальний запуск 27.10.2026, 32,186517050 с модельного часу; власний VCD/UART |
| Wokwi CLI 0.29.1 | віддалений запуск не використовувався; CI-токен відсутній |
| Diagram lint | немає помилок з'єднань, warning channelNames, атрибут документований Wokwi |
| PulseView | власні ID, ZOUT, address NACK та UART декодовані; SR/PVS і сирі знімки збережені |
| Captured test vector | 949 читань 0x47 із власного VCD, test_capture passed |
| Постійний журнал/reset/обрив | ЛР3, не реалізовано |
| Навантаження S1/S2/S3, стек, RTOS | ще не перевірено |

Host suites перевіряють 100 відліків нуля, розмах 5000/5001 mdps, строгі пороги входу/виходу, перший знак рівних піків, gaps/stale, uint32 wrap, кільця 64/8, незмінний snapshot, debounce, parser, NACK/timeout/ID та всі помилки конфігураційного запису. Runtime fake перевіряє також запас TX, export busy і незмінність експорту під час нової сесії. Це не доводить електричні параметри чи роботу адаптера на дротах.

Поріг coverage 85% рядків і 70% гілок перевищено; усі правила продукту перевірені явно, а не лише відсотком. assert.h зупиняє suite на першій невдачі, не дає автоматичного mock generation або окремого тестового звіту на кожну assertion. Board/HAL виключені з gcov. 4336 bytes до верхньої межі RAM не є виміряним запасом стека: linker, heap, переривання і майбутні стеки потребують перевірки.

Власний дослід підтвердив WHO_AM_I=68, двобайтові +100/−150/+200 °/с, сталу межу за raw 0/4095, два фізичні натискання, LED і відновлення через selftest. UART з VCD збігся з RFC2217, усі 69 рядків. Медіана SCL 10 мкс, ADC_MARK 50,000475 мс/66,225 мкс. [Захвати й ручний розбір](captures/README.md) містять межі вікон та SHA походження.

Команда imuaddr навмисно переводить Watch у fault до probe, тому дослід показує закриття діагностичною командою та реальний address NACK на 0x69. Раптову відмову штатної адреси на шині не створювали; помилки періодичного читання перевірені host fake. Початковий імпульс LED до runtime_init окремо зазначено в аналізі.

Попередній ліцензійний блокер усунуто наявним активним доступом, без trial чи зміни глобальних параметрів. Входи змінювалися на паузі; коротка симуляція не підтверджує навантаження S3, реальну електрику, flash або стек.

Компонентну схему створено заново через Flowcraft MCP за фактичними викликами runtime, Watch, gyro_z, board та HAL/CMSIS. [Вхід](figures/components.flowcraft.json), [SVG](figures/components.svg), [результат перевірки геометрії](figures/components.validation.json). Це напрямлений граф робочих компонентів, а не автомат станів або UML. Початкових і кінцевих станів немає. Пунктир позначає SensorBus callbacks. Прошивка й source ID не змінені.
