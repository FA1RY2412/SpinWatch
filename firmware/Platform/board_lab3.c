#include "board.h"
#include "main.h"
#include "sd_spi.h"
#ifdef SPINWATCH_RTOS
#include "rtos_support.h"
#endif
static volatile uint32_t button_time;
static SDCard card;
static bool spi_error;
static uint32_t spi_timeout;
uint32_t board_storage_diagnostic(void) { return spi_timeout; }
extern uint8_t _estack, _Min_Stack_Size;
void board_stack_paint(void) {
    uint32_t *p=(uint32_t *)((uintptr_t)&_estack-(uintptr_t)&_Min_Stack_Size);
    uint32_t *end=(uint32_t *)__get_MSP()-16;
    while(p<end) *p++=0xdeadbeefu;
}
uint32_t board_stack_used(void) {
    uint32_t *p=(uint32_t *)((uintptr_t)&_estack-(uintptr_t)&_Min_Stack_Size);
    while(p<(uint32_t *)&_estack && *p==0xdeadbeefu) ++p;
    return (uint32_t)((uintptr_t)&_estack-(uintptr_t)p);
}
void board_clock_init(void) {
    GPIO_InitTypeDef g={0};
    g.Pin=GPIO_PIN_6|GPIO_PIN_7|GPIO_PIN_9|GPIO_PIN_10;
    g.Mode=GPIO_MODE_OUTPUT_PP; g.Speed=GPIO_SPEED_FREQ_HIGH; HAL_GPIO_Init(GPIOA,&g);
    g.Pin=GPIO_PIN_1; g.Mode=GPIO_MODE_IT_RISING_FALLING; g.Pull=GPIO_PULLDOWN;
    HAL_GPIO_Init(GPIOA,&g);
    HAL_NVIC_SetPriority(EXTI0_1_IRQn,1,0); HAL_NVIC_EnableIRQ(EXTI0_1_IRQn);
}
uint32_t board_micros(void) {
    /* Scheduling clock only. Sub-millisecond intervals require GPIO/VCD. */
    return HAL_GetTick()*1000u;
}
void board_button_irq(void) {
    if(EXTI->RPR1&GPIO_PIN_1) { button_time=board_micros(); EXTI->RPR1=GPIO_PIN_1; }
    if(EXTI->FPR1&GPIO_PIN_1) EXTI->FPR1=GPIO_PIN_1;
#ifdef SPINWATCH_RTOS
    rtos_button_wake();
#endif
}
uint32_t board_button_time(void) { return button_time; }
void board_probe(unsigned pin, bool high) {
    GPIOA->BSRR=1u<<(pin+(high?0:16));
}
static uint8_t exchange(uint8_t value) {
#ifdef SPINWATCH_RTOS
    /* One SPI byte is a bounded non-preemptible register transaction. The
       sector remains preemptible between bytes; HAL timeouts cannot run
       while IRQs are masked, so the failure path has a finite spin budget. */
    uint32_t mask=__get_PRIMASK();
    __disable_irq();
    unsigned budget=4096;
    while(!(SPI1->SR&SPI_SR_TXE) && --budget) {}
    if(!budget) {
        spi_timeout=0x30000000u|SPI1->SR; spi_error=true;
        if(!mask) __enable_irq();
        return 255;
    }
    *(volatile uint8_t *)&SPI1->DR=value;
    budget=4096;
    while(!(SPI1->SR&SPI_SR_RXNE) && --budget) {}
    uint8_t result;
    if(!budget) { spi_timeout=0x40000000u|SPI1->SR; spi_error=true; result=255; }
    else result=*(volatile uint8_t *)&SPI1->DR;
    if(!mask) __enable_irq();
    return result;
#else
    uint32_t start=HAL_GetTick();
    while(!(SPI1->SR&SPI_SR_TXE)) if((uint32_t)(HAL_GetTick()-start)>2u && !(SPI1->SR&SPI_SR_TXE)) {
        spi_timeout=0x10000000u|((HAL_GetTick()-start)<<16)|SPI1->SR;
        spi_error=true; return 255;
    }
    *(volatile uint8_t *)&SPI1->DR=value;
    while(!(SPI1->SR&SPI_SR_RXNE)) if((uint32_t)(HAL_GetTick()-start)>2u && !(SPI1->SR&SPI_SR_RXNE)) {
        spi_timeout=0x20000000u|((HAL_GetTick()-start)<<16)|SPI1->SR;
        spi_error=true; return 255;
    }
    return *(volatile uint8_t *)&SPI1->DR;
#endif
}
static void select_card(bool active) {
    if(!active) {
        uint32_t start=HAL_GetTick();
        while(SPI1->SR&SPI_SR_BSY) if((uint32_t)(HAL_GetTick()-start)>2u) { spi_error=true; break; }
    }
    board_probe(8,!active);
}
static void fast(bool on) {
    SPI1->CR1=0;
    SPI1->CR1=SPI_CR1_MSTR|SPI_CR1_SSM|SPI_CR1_SSI|
        (on?(3u<<SPI_CR1_BR_Pos):(6u<<SPI_CR1_BR_Pos));
    SPI1->CR2=SPI_CR2_FRXTH|(7u<<SPI_CR2_DS_Pos);
    SPI1->CR1|=SPI_CR1_SPE;
}
bool board_storage_init(void) {
    __HAL_RCC_SPI1_CLK_ENABLE();
    GPIO_InitTypeDef g={0};
    g.Pin=GPIO_PIN_3|GPIO_PIN_4|GPIO_PIN_5; g.Mode=GPIO_MODE_AF_PP;
    g.Alternate=GPIO_AF0_SPI1; g.Speed=GPIO_SPEED_FREQ_HIGH; g.Pull=GPIO_NOPULL;
    HAL_GPIO_Init(GPIOB,&g);
    g.Pin=GPIO_PIN_8; g.Mode=GPIO_MODE_OUTPUT_PP; HAL_GPIO_Init(GPIOA,&g);
    select_card(false); spi_error=false;
    card=(SDCard){exchange,select_card,fast,HAL_GetTick,false,false};
    return sd_spi_init(&card) && !spi_error;
}
SectorIO board_storage(void) { return sd_spi_sectors(&card); }
