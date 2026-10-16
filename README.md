# SpinWatch

Голуб Денис Дмитрович, ІО-32. Стенд знакової кутової швидкості Z на STM32C031C6. Кнопка керує сесією, потенціометр фіксує межу 30..180 °/с, MPU6050 дає швидкість. Калібровка нуля й гістерезис утворюють епізоди з тривалістю та знаком піка.

Ubuntu 24.04, Docker, STM32 HAL, Wokwi.

```sh
make build
make test
make sanitize
make coverage
```

[Вимоги](docs/PRD.md) · [Архітектура](docs/architecture.md) · [Підключення](docs/pinout.md) · [Перевірки](docs/verification.md)

UART 115200 8N1: start, stop, status, export, selftest, imuaddr 0x68/0x69. Історія 64 епізодів і 8 сесій тільки в RAM. FR-12 із постійним носієм належить до ЛР3. Модель не обчислює кут або лінійне прискорення.
