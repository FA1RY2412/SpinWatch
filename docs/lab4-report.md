# ЛР4: SpinWatch

Голуб Денис Дмитрович, ІО-32. Nucleo-C031C6, FreeRTOS-Kernel11.1.0,
GCC/ARM_CM0, heap4, tick1000Hz. Ubuntu24.04, Docker, STM32 HAL, Wokwi.

[Задачі й взаємодія](rtos-design.md) · [Вимірювання та H1--H6](comparison.md)

Парні вимірювання14.11.2026: super loop3603970MCUms та RTOS3603978MCUms
безперервного S2,один boot,0logged faults,по60durable SD records.
Негативний fullS3 RTOS:UART-progress до133248MCUms,9/32ACK,23/80exports.
FR02/05/09/10/14 failed. Це результат дослідженої конфігурації, не доказ
неможливості інших реалізацій. OS-COST і OS-TICK також мають неповне покриття.
Фізичні FTL/brownout не моделюються; host/native closest checks описані окремо.

Власні manifests,raw UART,VCD,SD,ELF/source identities і результати містяться
у `../../../../Lab04/Work`: `checklist.json`, `FR-result-20261114.json`,
`paired-S2-result.json`, `os-experiments-result.json`, `memory-audit.json`.
Фінальний PDF: `../../../../Lab04/Reports/ІО-32_Денис_Голуб_Лабораторна_робота_4.pdf`.
У звіті наведено обидва підходи, всі шість OS experiments, гіпотези, проблему
живості під навантаженням та обґрунтований вибір super loop для поточного MCU.
