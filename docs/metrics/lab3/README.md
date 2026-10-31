> **29.10.2026:** Второй pilot показал недостоверный Clock16. Текущий кандидат использует HAL tick с квантизацией 1 мс, CPU busy недоступен; короткие интервалы требуют GPIO/VCD. Новый кандидат ещё не проверен в Wokwi. Старые значения и описания ниже относятся к предыдущим версиям.

## Current measurements (29.10.2026)

See `../../../../../../Lab03/Work/gui-visit4/` for current UART, VCD, images, summaries and SHA. Tested source `350f98aa`, ELF `27b576ef`; HAL resolution 1 ms, CPU busy unavailable. S2 has 58/60 attempts; S3 has 30 UART responses but only 5 VCD ACK. UART burst and END_STALE remain unresolved. Historical files below describe earlier builds.


# Вимірювання ЛР3 SpinWatch

Стан 28.10.2026: перший короткий Wokwi pilot негативний. На ELF c747d07d внутрішній час давав невалідні різниці, calibration завершилась END_ZERO. UART, два VCD та образ збережено у власному Work/gui-visit1. S1/S2/S3 не починались. Нова збірка після змін таймера і форматування ще потребує повторного pilot; host-перевірки не замінюють його.

## Час

TIM3 бере 48 MHz PCLK, PSC=47, ARR=65535. Один відлік дорівнює 1 мкс, а не одному такту CPU. uint32 us переповнюється через 71,58 хв; різниці коректні за інтервалу менше одного повного оберту. Після негативного pilot замість UIF/high використано накопичення uint16 різниць CNT. board_micros має бути викликана хоча б раз за 65,536 мс; perf hooks SysTick роблять це кожну 1 мс, у тому числі під час блокувального foreground I/O. Довге маскування IRQ порушить цю передумову. Host test перевіряє 5 млн змінних кроків і uint32 wrap; перевірка в моделі ще попереду. Платформа не використовує DWT. Час HAL ms має незалежну квантизацію 1 мс, але походить від того самого модельного годинника, тому не є незалежним фізичним еталоном.

STAT містить n/min_us/avg_us/max_us. Після stats reset починається нове вікно. PERIOD містить min/max джитеру інтервалів відносно 10/50 мс і число пропущених повних періодів. Поле disabled рахує релізи, коли IMU вимкнено після відмови; воно не є числом успішних читань. STAT loop вимірює початок-початок runtime_poll, включно з поверненням у main. Мінімум 1000 запусків IMU потрібен для кожного навантаження. Рядки stats читаються послідовно, їхні n можуть відрізнятися на час виводу.

BTN містить raw_us з останнього rising IRQ, ack_us перед реакцією та done_us після неї. post_ms рахує затримку після 30-мс debounce від першого спостереження candidate в циклі. Це не гарантує, що весь фізичний натиск був спостережений. Потрібно порівняти кнопку PA1 і probe PA7 у VCD. FR-05 зіставляється з максимумом після підтвердження, повна затримка також наводиться окремо.

CMD rx_us з RX ISR та done_us показує час до постановки відповіді в TX. Завершення короткого status на дроті для FR-09 визначається кінцем UART-рядка, а не CMD done_us. Буферизація RFC2217/USB не входить до часу MCU.

LOAD busy_permille підсумовує час виконаної роботи foreground і час ISR поза нею. ISR усередині задачі не додається двічі. Порожні перевірки RX/export та обертання циклу не включено. Це оцінка частки прикладної роботи з накладними витратами вимірювання, не вимір споживання струму. Без WFI процесор фізично продовжує виконувати порожній цикл. Вартість probes і TIM3 reads треба виміряти у новому захваті.

## Пам'ять і походження

[memory-baseline.json](memory-baseline.json) прив'язано до SHA ELF. У новій збірці ELF b365c755 .data=104, .bss=7448, разом 7552 байтів статичної RAM. Лінкер резервує ще 512 heap і 2048 MSP, залишок після цих резервів 2176. GNU size включає 8 байтів init/fini arrays до data і heap/stack reserve до bss; сліпе text+data/bss без секцій тут дає іншу величину RAM. Flash 28536/32768, запас 4232 байтів після заміни загального printf на обмежений integer formatter. [Поточна пам’ять](post-pilot-memory.json), [перевірки](post-pilot-verification.json). Попередні JSON збережені як історичні зрізи.

Найбільший згенерований GCC frame 272 байти у bus_write, runtime_poll 104, status 72, main 64. Це frames, не повний стек. Ланцюжок main → runtime_poll → start → gyro_z_init → bus_write → write_phase → wait_i2c уже дає 560 байтів плюс callbacks і IRQ. Prebuilt newlib/libgcc не мають .su у цьому проєкті. Повна статична верхня межа не встановлена. У негативному pilot stats показала MSP 812 та heap peak 0; це один зразок старого ELF, не worst case і не метрики нової версії. Остаточні runtime значення ще невідомі.

[pre-gui-baseline.json](pre-gui-baseline.json) є переліком входів перед випробуваннями. simulation_run=false навмисно. Старі захвати з docs/captures належать до ЛР2 і не є доказами часових властивостей ЛР3.

Команди аналізу:

```sh
python3 tools/prepare_lab3.py --manifest docs/metrics/lab3/run-01-inputs.json
python3 tools/lab3_metrics.py docs/metrics/lab3/run-01-uart.txt --output docs/metrics/lab3/run-01-analysis.json
python3 tools/lab3_sd_image.py local/spinwatch-episodes.img --output docs/metrics/lab3/run-01-card.json
```

Скрипти не домальовують відсутні числа. CRC-перевірка образу не доводить фізичне збереження при brownout або відсутність collateral damage всередині FTL.
