#include "board.h"
#include "main.h"
#include "sd_spi.h"
#ifdef SPINWATCH_RTOS
#include "rtos_support.h"
#endif
static volatile uint32_t button_time;
static SDCard card;
static volatile bool spi_error;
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
static const uint8_t *spi_tx;
static uint8_t *spi_rx;
static volatile uint16_t spi_count,spi_at;
static volatile bool spi_receiving;
static bool release_pending;
static uint16_t last_progress;
static uint32_t spi_began;
#define SPI_IRQS (SPI_CR2_RXNEIE | SPI_CR2_TXEIE | SPI_CR2_ERRIE)

static void spi_abort(void) {
    SPI1->CR2 &= ~SPI_IRQS;
    release_pending=true;
    spi_count=0;
    spi_receiving=false;
    spi_began=HAL_GetTick();
}
static bool spi_idle(void) {
    if(SPI1->SR & SPI_SR_BSY) {
        if(HAL_GetTick()-spi_began<10u) return false;
        spi_timeout=0x50000000u|SPI1->SR;
        spi_error=true;
        __HAL_RCC_SPI1_FORCE_RESET();
        __HAL_RCC_SPI1_RELEASE_RESET();
    }
    if(SPI1->SR & SPI_SR_RXNE) (void)*(volatile uint8_t *)&SPI1->DR;
    return true;
}
static void select_card(bool active) {
    release_pending=false;
    board_probe(8,!active);
}
void board_storage_service(void) {
    if(release_pending && spi_idle()) select_card(false);
}

void SPI1_IRQHandler(void) {
    uint32_t status=SPI1->SR;
    if(status & (SPI_SR_OVR|SPI_SR_MODF)) {
        spi_timeout=0x60000000u|status;
        spi_error=true;
        SPI1->CR2 &= ~SPI_IRQS;
        return;
    }
    if(!spi_count) { SPI1->CR2 &= ~SPI_IRQS; return; }
    if(spi_receiving && (status & SPI_SR_RXNE)) {
        uint8_t byte=*(volatile uint8_t *)&SPI1->DR;
        if(spi_rx) spi_rx[spi_at]=byte;
        ++spi_at;
        spi_receiving=false;
        if(spi_at==spi_count) { SPI1->CR2 &= ~SPI_IRQS;return; }
    }
    if(!spi_receiving) {
        if(SPI1->SR & SPI_SR_TXE) {
            spi_receiving=true;
            SPI1->CR2=(SPI1->CR2 & ~SPI_CR2_TXEIE)|SPI_CR2_RXNEIE|SPI_CR2_ERRIE;
            *(volatile uint8_t *)&SPI1->DR=spi_tx?spi_tx[spi_at]:255;
        } else SPI1->CR2 |= SPI_CR2_TXEIE;
    }
}

static int transfer(const uint8_t *tx,uint8_t *rx,unsigned n) {
    if(spi_error) return 0;
    if(!spi_count) {
        if(!spi_idle()) return -1;
        if(spi_error) return 0;
        spi_tx=tx;spi_rx=rx;spi_at=0;last_progress=0;spi_receiving=false;
        spi_began=HAL_GetTick();
        spi_count=(uint16_t)n;
        SPI1->CR2 |= SPI_CR2_TXEIE|SPI_CR2_ERRIE;
        return -1;
    }
    if(spi_at==spi_count && !(SPI1->SR & SPI_SR_BSY)) {
        spi_count=0;
        return 1;
    }
    uint16_t progress=spi_at;
    if(progress!=last_progress) {
        last_progress=progress;
        spi_began=HAL_GetTick();
    }
    if(HAL_GetTick()-spi_began<10u) return -1;
    spi_timeout=0x70000000u|SPI1->SR;
    spi_abort();spi_error=true;
    return 0;
}
static void fast(bool on) {
    SPI1->CR1=0;
    SPI1->CR1=SPI_CR1_MSTR|SPI_CR1_SSM|SPI_CR1_SSI|
        (on?(3u<<SPI_CR1_BR_Pos):(6u<<SPI_CR1_BR_Pos));
    SPI1->CR2=SPI_CR2_FRXTH|(7u<<SPI_CR2_DS_Pos);
    SPI1->CR1|=SPI_CR1_SPE;
}
void board_storage_begin(void) {
    __HAL_RCC_SPI1_CLK_ENABLE();
    GPIO_InitTypeDef g={0};
    g.Pin=GPIO_PIN_3|GPIO_PIN_4|GPIO_PIN_5; g.Mode=GPIO_MODE_AF_PP;
    g.Alternate=GPIO_AF0_SPI1; g.Speed=GPIO_SPEED_FREQ_HIGH; g.Pull=GPIO_NOPULL;
    HAL_GPIO_Init(GPIOB,&g);
    g.Pin=GPIO_PIN_8; g.Mode=GPIO_MODE_OUTPUT_PP; HAL_GPIO_Init(GPIOA,&g);
    spi_abort();
    spi_error=false;
    HAL_NVIC_SetPriority(SPI1_IRQn,2,0);
    HAL_NVIC_EnableIRQ(SPI1_IRQn);
    card=(SDCard){.transfer=transfer,.abort_transfer=spi_abort,.idle=spi_idle,
                  .select=select_card,.fast=fast,.millis=HAL_GetTick};
}
int board_storage_poll(void) {
    int result = sd_spi_init_step(&card);
    return spi_error ? 0 : result;
}
SectorIO board_storage(void) { return sd_spi_sectors(&card); }
