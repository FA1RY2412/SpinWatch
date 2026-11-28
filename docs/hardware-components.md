# Компоненти SpinWatch

Голуб Денис Дмитрович, ІО-32. Середовище Ubuntu 24.04, Docker, STM32 HAL, Wokwi.

| Компонент | Призначення | Параметри й альтернатива |
|---|---|---|
| Nucleo-C031C6 | HAL, UART, час, GPIO, ADC, I2C | Cortex-M0+, 48 MHz, 32 KiB flash, 12 KiB RAM. Замінювати MCU без виміряної потреби не потрібно |
| MPU6050 | Знакова ωZ | AD0=0, 0x68; WHO_AM_I 0x75=0x68; GYRO_CONFIG 0x1B=0, ±250 dps, 131 LSB/(dps). ZOUT 0x47/0x48, big endian signed. Акселерометр вимірює іншу величину |
| Потенціометр 10 кОм | Межа 30..180 dps | 3V3/GND/SIG, PA0 ADC1_IN0, 12 bit. UART не замінює потрібний аналоговий вхід |
| Кнопка | Початок/завершення сесії | PA1 pulldown, натискання HIGH; debounce 30 ms, одна дія до відпускання |
| LD4 і UART | Епізод і журнал | PA5 HIGH лише під час епізоду; UART 115200 8N1; selftest показує справність окремо |

MPU конфігурується PWR_MGMT_1=1, SMPLRT_DIV=9, CONFIG=3, GYRO_CONFIG=0. DLPF задає базову частоту 1 kHz, дільник дає 100 Hz. App не інтегрує швидкість у кут і не оцінює RPM. Saturation поблизу ±250 dps означає межу діапазону, не точне вимірювання швидшого руху.

Носій FR-12 не входить до поточної схеми. ЛР3 потребує зовнішньої SPI NOR, її драйвера і перевірок reset/обриву/CRC. Це свідоме розширення стенда, а не виконана функція.

Джерела: [ST DS13867](https://www.st.com/resource/en/datasheet/stm32c031c6.pdf), таблиці pin/AF; [UM2953](https://www.st.com/resource/en/user_manual/um2953-stm32c0-nucleo64-board-mb1717-stmicroelectronics.pdf), §6.5, §6.9, рис.7, табл.11; [MPU6050 register map](https://invensense.tdk.com/wp-content/uploads/2015/02/MPU-6000-Register-Map1.pdf), §4.4, §4.14, §4.28; [Wokwi MPU6050](https://docs.wokwi.com/parts/wokwi-mpu6050), rotationZ у °/с; [потенціометр](https://docs.wokwi.com/parts/wokwi-potentiometer); [кнопка](https://docs.wokwi.com/parts/wokwi-pushbutton). Wokwi не підтверджує електричні фронти, точність реального сенсора, brownout або струм.
