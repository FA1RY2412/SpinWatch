# Захвати SpinWatch

Нових VCD/SR/PVS немає. Спроба запуску встановленого Wokwi завершилася повідомленням Your Wokwi license has expired. CLI v0.29.1 не запускає симуляцію без WOKWI_CLI_TOKEN. Trial не активовано.

Не підтверджені незалежно: I2C WHO_AM_I і двобайтове ZOUT, NACK на шині, UART 115200, GPIO кнопки, період ADC_MARK та одночасна робота компонентів. Тести з fake bus не є захватами. Старі записи іншої моделі продукту не використовуються як докази SpinWatch.

Після відновлення доступу: запустити цю прошивку, виконати selftest, start, змінити rotationZ на +100/-150/0 °/с, натиснути кнопку stop, змінити ADC, виконати imuaddr 0x69 і повернути 0x68. Записати D0=SCL, D1=SDA, D2=UART_TX, D3=BUTTON, D4=ADC_MARK, D5=LED, D6=UART_RX; trigger off. channelNames відповідає документації Wokwi, хоча registry lint CLI попереджає про цей атрибут.

Для кожного нового запису зберегти фактичний час, SHA source/ELF/diagram, VCD, SR/PVS, декод sigrok і знімок PulseView. WHO_AM_I: write address D0, register75, read D1, data68. ZOUT: register47, два знакових байти. 0x69 при AD0=0 має дати address NACK; без запису це очікування, не результат. ADC перевірити за raw 0/4095 і періодом маркера, не за цифровим декодером.
