# Захвати ЛР3 SpinWatch

Перший pilot збережено у власному Lab03/Work/gui-visit1: pilot.uart.txt, pilot-auto.vcd (I²C/UART), pilot-logic.vcd (timing probes), pilot-results.json та vcd-imu-analysis.json. Це негативний запуск ELF c747d07d, не S1/S2/S3. Часові STAT із підтіканням uint32 відкинуто; VCD показує 24,935 мс між IMU starts під час calibration. Старі VCD ЛР2 не замінюють нових запусків.

Окремий timing analyzer підключений так: D0 PA6 IMU, D1 PA7 BUTTON_ACK, D2 PA9 STORE, D3 PA10 EXPORT, D4 PA2 UART_TX, D5 PA3 UART_RX, D6 PA1 BUTTON, D7 PA4 ADC. Початковий аналізатор I²C ЛР2 лишається на схемі для короткого стартового/шинного захвату. Довгий повний захват I²C за годину перевищить буфер, тому година підтверджується UART-статистиками й окремими короткими VCD-вікнами.

Спочатку зберегти UART, потім зупинити свій simulator і зберегти raw VCD до будь-якого наступного старту. Для кожного файлу зберегти SHA, source ID, SHA ELF/diagram/wokwi.toml, фактичні межі модельного часу, номер сценарію, команди та параметри аналізатора. Перетворення у SR не повинно стискати паузи.

Порівняти ширину PA6 з STAT imu і період PA6 з PERIOD imu на тому самому вікні після stats reset. UART status рахувати від кінця newline RX до кінця відповідного рядка TX. Для 30 натискань порівняти PA1 → PA7 та MCU BTN; розбіжність включатиме timestamp IRQ, дебаунс, GPIO wrapper і квант 1 мкс. Навести фактичні min/avg/max, число подій та помилку квантування після отримання даних.
