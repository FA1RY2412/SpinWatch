#include "main.h"
#include "rtos_support.h"

/* HAL keeps a separate 1 ms timebase when SysTick belongs to FreeRTOS. */
HAL_StatusTypeDef HAL_InitTick(uint32_t priority) {
    (void)priority;
    __HAL_RCC_TIM3_CLK_ENABLE();
    TIM3->CR1 = 0;
    TIM3->PSC = SystemCoreClock / 1000000u - 1u;
    TIM3->ARR = 999u;
    TIM3->EGR = TIM_EGR_UG;
    TIM3->SR = 0;
    TIM3->DIER = TIM_DIER_UIE;
    HAL_NVIC_SetPriority(TIM3_IRQn, 0, 0);
    HAL_NVIC_EnableIRQ(TIM3_IRQn);
    TIM3->CR1 = TIM_CR1_CEN;
    return HAL_OK;
}
void TIM3_IRQHandler(void) {
    rtos_irq_enter();
    if (TIM3->SR & TIM_SR_UIF) {
        TIM3->SR = 0;
        HAL_IncTick();
    }
    rtos_irq_leave();
}
uint32_t rtos_clock_us(void) {
    /* Atomic 32-bit load; resolution is 1 ms, not 1 us. Combining the
       separately modelled UIF/CNT and HAL epochs produced negative deltas
       in the native probe. Fine costs and task timelines use GPIO/VCD.
       Do not charge the HAL tick's own epoch increment as 1000 us of IRQ. */
    return HAL_GetTick() * 1000u;
}
