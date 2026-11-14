# SpinWatch

Голуб Денис Дмитрович, ІО-32. Стенд знакової кутової швидкості Z на STM32C031C6. Кнопка керує сесією, потенціометр фіксує межу 30..180 °/с, MPU6050 дає швидкість. Калібровка нуля й гістерезис утворюють епізоди з тривалістю та знаком піка.

Ubuntu 24.04, Docker, STM32 HAL, Wokwi.

Поточна реалізація — FreeRTOS-Kernel 11.1.0, GCC/ARM_CM0. Власні Watch,
драйвери та CRC-журнал походять із SpinWatch ЛР3. Порівняння 14.11.2026
на тому самому стенді: обидві версії пройшли безперервний годинний S2,
по 60 durable записів. Повний S3 RTOS припинив UART-прогрес на 133248 мс:
9/32 реакцій кнопки і 23/80 завершених експортів; FR-02,05,09,10,14 failed.

[Вимоги](docs/PRD.md) · [Архітектура](docs/architecture.md) ·
[Задачі FreeRTOS](docs/rtos-design.md) · [Порівняння](docs/comparison.md) ·
[Підсумок ЛР4](docs/lab4-report.md) · [Підключення](docs/pinout.md)

Звіт ЛР1 ·
[Звіт ЛР2](docs/lab2/ІО-32_Денис_Голуб_Лабораторна_робота_2.pdf)

```sh
make build
make test
make sanitize
make coverage
```

[Вимоги](docs/PRD.md) · [Архітектура](docs/architecture.md) · [Підключення](docs/pinout.md) · [Перевірки](docs/verification.md)

UART 115200 8N1: start, stop, status, export, selftest, imuaddr 0x68/0x69. Історія 64 епізодів і 8 сесій у RAM. Модель не обчислює кут або лінійне прискорення.

## Вимірювання

Fine timing — native GPIO/VCD. HAL і runtime counters квантовані 1 мс;
віднімання IRQ не є точним instruction time. Порівняльні ELF, входи, UART,
VCD та SD-образи ідентифіковано у Lab04/Work, метод — у comparison.md.
Статична пам'ять SL/RTOS: flash20604/28040 Б, linker RAM10112/12256 Б.
RTOS має лише 32 Б linker slack; стеки HWM і heap наведено окремо.

Історичні вимірювання власної ЛР3: [метрики](docs/metrics/lab3/README.md),
[базова лінія](docs/baseline-lab4.md). Їхні ідентичності й умови відрізняються
від парних вимірювань 14.11.2026. Фізичні SD FTL/brownout не перевірені.


## Звіти та виміряна прошивка

- [ЛР3: фінальний звіт](docs/lab3/ІО-32_Денис_Голуб_Лабораторна_робота_3.pdf)
- [ЛР4: фінальний звіт](docs/lab4/ІО-32_Денис_Голуб_Лабораторна_робота_4.pdf)

- ЛР4: [ELF](docs/firmware/lab4/firmware.elf) і [HEX](docs/firmware/lab4/firmware.hex) виміряної збірки, яку запускає [wokwi.toml](wokwi.toml).
