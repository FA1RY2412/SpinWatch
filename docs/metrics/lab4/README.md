# Власні вимірювання ЛР4 SpinWatch

Парний день:14.11.2026. [Порівняння](../../comparison.md), [задачі](../../rtos-design.md).

Першоджерела поза репозиторієм: [Lab04/Work](../../../../../../Lab04/Work).
Кожен run має input manifest, ELF hash, raw UART, native VCD/SD там, де вони
належать відповідній перевірці. Рівні host/ARM/model/physical розділені.

- [Матриця FR](../../../../../../Lab04/Work/FR-result-20261114.json)
- [Парний S2](../../../../../../Lab04/Work/paired-S2-result.json)
- [S2 super loop](../../../../../../Lab04/Work/runs/S2-lab3/S2.result.json)
- [S2 FreeRTOS](../../../../../../Lab04/Work/runs/S2-rtos/S2.result.json)
- [Шість OS experiments](../../../../../../Lab04/Work/os-experiments-result.json)
- [OS costs](../../../../../../Lab04/Work/os-cost-result.json)
- [Пам'ять](../../../../../../Lab04/Work/memory-audit.json)
- [Restart/cut](../../../../../../Lab04/Work/native-recovery-result.json)
- [Fault/recovery](../../../../../../Lab04/Work/fault-recovery-result.json)

FR02/05/09/10/14 failed під full S3; короткі позитивні фрагменти та S2 не
перетворюють їх на pass. Фізичний FTL/brownout не моделюється.
