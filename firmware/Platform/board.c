#include "board.h"
#include "main.h"
#include "tx_queue.h"
#include "i2c_session.h"
#include "limit_input.h"
#ifdef SPINWATCH_RTOS
#include "rtos_support.h"
#include "priority_tx.h"
#define TxQueue PriorityTx
#define tx_enqueue priority_tx_enqueue
#define tx_begin priority_tx_begin
#define tx_complete priority_tx_complete
#define tx_cancel priority_tx_cancel
#define tx_free priority_tx_free
#endif

extern UART_HandleTypeDef huart2;
static ADC_HandleTypeDef adc;
static bool adc_ready;
static bool initialize_adc(void);
static volatile uint16_t rx_head, rx_tail;
static volatile bool rx_overflow;
static uint8_t rx_ring[256];
static uint32_t rx_lines[16], command_time;
static volatile unsigned line_head,line_tail;
static TxQueue tx;
#ifdef SPINWATCH_RTOS
void board_output_class(bool bulk) { priority_tx_select(&tx,bulk); }
#endif
static uint32_t bus_started;

/* The sensor adapter needs 120 us of bus settling at 100 kHz.  Accumulate
 * down-counter deltas, including wrap, without relying on a DWT counter. */
static void sensor_settle(void) {
    /* Reuse the original driver delay. The RTOS owns the tick interrupt,
       but reading its down-counter is safe; this local accumulator handles
       wrap at either tick rate. A 1 ms statistics clock must not turn the
       peripheral's 120 us settle into a full millisecond. */
    uint32_t ticks = 120u * (SystemCoreClock / 1000000u);
    uint32_t last = SysTick->VAL;
    while (ticks != 0u) {
        uint32_t now = SysTick->VAL;
        uint32_t step = (last >= now) ? last - now : (SysTick->LOAD - now) + last + 1u;
        ticks = step >= ticks ? 0u : ticks - step;
        last = now;
    }
}
static BusResult wait_i2c(uint32_t flag) {
    for (;;) {
        uint32_t status = I2C1->ISR;
        if (status & I2C_ISR_NACKF) return BUS_NACK;
        if (status & (I2C_ISR_BERR | I2C_ISR_ARLO | I2C_ISR_OVR)) return BUS_ERROR;
        if (status & flag) return BUS_OK;
        if ((uint32_t)(HAL_GetTick() - bus_started) >= 10u) return BUS_TIMEOUT;
    }
}
static void clear_i2c(void) {
    I2C1->ICR = I2C_ICR_STOPCF | I2C_ICR_NACKCF | I2C_ICR_BERRCF | I2C_ICR_ARLOCF | I2C_ICR_OVRCF;
}
static BusResult finish_i2c(BusResult result) {
    if (result != BUS_OK || (I2C1->ISR & I2C_ISR_BUSY)) {
        I2C1->CR2 |= I2C_CR2_STOP;
        I2C1->CR1 &= ~I2C_CR1_PE;
        I2C1->CR1 |= I2C_CR1_PE;
    }
    clear_i2c();
    I2C1->CR2 = 0;
    return result;
}
/* TXIS can precede completion of the address/previous byte in the model.
 * At 100 kHz nine wire clocks need 90 us; 120 us provides margin. */
static BusResult sensor_start(void *context, uint8_t address, size_t count, bool read) {
    (void)context; clear_i2c();
    I2C1->CR2 = ((uint32_t)address << 1) | ((uint32_t)count << 16) |
                 I2C_CR2_AUTOEND | I2C_CR2_START | (read ? I2C_CR2_RD_WRN : 0u);
    if (!read) sensor_settle();
    return BUS_OK;
}
static BusResult sensor_send(void *context, uint8_t byte) {
    (void)context; BusResult r = wait_i2c(I2C_ISR_TXIS);
    if (r == BUS_OK) { I2C1->TXDR = byte; sensor_settle(); }
    return r;
}
static BusResult sensor_receive(void *context, uint8_t *byte) {
    (void)context; BusResult r = wait_i2c(I2C_ISR_RXNE);
    if (r == BUS_OK) *byte = (uint8_t)I2C1->RXDR;
    return r;
}
static BusResult sensor_stop(void *context) {
    (void)context; BusResult r = wait_i2c(I2C_ISR_STOPF);
    if (r == BUS_OK) { clear_i2c(); sensor_settle(); }
    return r;
}
static void sensor_finish(void *context, BusResult r) { (void)context; (void)finish_i2c(r); }
static I2cOperations sensor_ops = {NULL,sensor_start,sensor_send,sensor_receive,sensor_stop,sensor_finish};
static BusResult bus_read(void *context, uint8_t address, uint8_t reg, uint8_t *data, size_t n) {
    (void)context;
    /* Keep receive and error interrupts active while deferring UART TX work
     * during the timing-sensitive polled I2C read. */
    uint32_t mask = __get_PRIMASK();
    __disable_irq();
    uint32_t tx_interrupts = USART2->CR1 & (USART_CR1_TXEIE_TXFNFIE | USART_CR1_TCIE);
    USART2->CR1 &= ~(USART_CR1_TXEIE_TXFNFIE | USART_CR1_TCIE);
    if (!mask) __enable_irq();

    bus_started = HAL_GetTick();
    BusResult result = i2c_register_read(&sensor_ops, address, reg, data, n);

    mask = __get_PRIMASK();
    __disable_irq();
    USART2->CR1 |= tx_interrupts;
    if (!mask) __enable_irq();
    return result;
}
static BusResult bus_write(void *context, uint8_t address, uint8_t reg, const uint8_t *data, size_t n) {
    (void)context; bus_started=HAL_GetTick(); return i2c_register_write(&sensor_ops,address,reg,data,n);
}
SensorBus board_sensor_bus(void) { return (SensorBus){NULL, bus_read, bus_write}; }

static void transmit_next(void) {
    const uint8_t *span;
    size_t count = tx_begin(&tx, &span);
    if (count && HAL_UART_Transmit_IT(&huart2, (uint8_t *)span, (uint16_t)count) != HAL_OK)
        tx_cancel(&tx);
}
int board_put_char(int value) {
    uint32_t mask = __get_PRIMASK();
    __disable_irq();
    bool accepted = tx_enqueue(&tx, (uint8_t)value);
    transmit_next();
    if (!mask) __enable_irq();
    return accepted ? value : -1;
}
void HAL_UART_TxCpltCallback(UART_HandleTypeDef *uart) {
    if (uart != &huart2) return;
    tx_complete(&tx);
    transmit_next();
}
bool board_tx_overflow(void) {
    uint32_t mask = __get_PRIMASK();
    __disable_irq(); bool value = tx.overflow; tx.overflow = false;
    if (!mask) __enable_irq();
    return value;
}
void board_uart_rx_irq(void) {
    uint32_t flags = USART2->ISR;
    if (flags & (USART_ISR_ORE | USART_ISR_FE | USART_ISR_NE | USART_ISR_PE)) {
        USART2->ICR = USART_ICR_ORECF | USART_ICR_FECF | USART_ICR_NECF | USART_ICR_PECF;
        rx_overflow = true;
    }
    if (!(flags & USART_ISR_RXNE_RXFNE)) return;
    uint8_t rx_byte = (uint8_t)USART2->RDR;
    uint16_t next = (uint16_t)((rx_head + 1u) & 255u);
    if (next == rx_tail) rx_overflow = true;
    else {
        if(rx_byte=='\n') {
            unsigned next_line=(line_head+1u)&15u;
            if(next_line==line_tail) rx_overflow=true;
            else { rx_lines[line_head]=board_micros(); line_head=next_line; }
        }
        rx_ring[rx_head] = rx_byte; rx_head = next;
    }
#ifdef SPINWATCH_RTOS
    if (rx_byte == '\n') rtos_uart_wake();
#endif
}
int board_get_char(void) {
    if (rx_head == rx_tail) return -1;
    uint8_t value = rx_ring[rx_tail];
    rx_tail = (uint16_t)((rx_tail + 1u) & 255u);
    if(value=='\n' && line_head!=line_tail) {
        command_time=rx_lines[line_tail]; line_tail=(line_tail+1u)&15u;
    }
    return value;
}
bool board_rx_overflow(void) {
    uint32_t mask = __get_PRIMASK();
    __disable_irq();
    bool value = rx_overflow;
    rx_overflow = false;
    if (value) { rx_tail=rx_head; line_tail=line_head; }
    if (!mask) __enable_irq();
    return value;
}
bool board_button(void) { return HAL_GPIO_ReadPin(GPIOA, GPIO_PIN_1) == GPIO_PIN_SET; }
void board_led(bool on) { HAL_GPIO_WritePin(GPIOA, GPIO_PIN_5, on ? GPIO_PIN_SET : GPIO_PIN_RESET); }
/* ADC samples are candidates for the next session. watch_start() alone
 * latches the speed threshold; periodic reads do not change an active one. */
static bool limit_prepare(void *unused) {
    (void)unused;
    if (!adc_ready) adc_ready = initialize_adc();
    return adc_ready;
}
static bool limit_begin(void *unused) {
    (void)unused;
    HAL_GPIO_WritePin(GPIOA, GPIO_PIN_4, GPIO_PIN_SET);
    return HAL_ADC_Start(&adc) == HAL_OK;
}
static bool limit_sample(void *unused, uint16_t *value) {
    (void)unused;
    if (HAL_ADC_PollForConversion(&adc, 2) != HAL_OK) return false;
    *value = (uint16_t)HAL_ADC_GetValue(&adc);
    return true;
}
static bool limit_end(void *unused) {
    (void)unused;
    bool stopped = HAL_ADC_Stop(&adc) == HAL_OK;
    HAL_GPIO_WritePin(GPIOA, GPIO_PIN_4, GPIO_PIN_RESET);
    return stopped;
}
static void limit_invalidate(void *unused) {
    (void)unused;
    (void)HAL_ADC_DeInit(&adc);
    adc_ready = false;
}
bool board_read_limit(uint16_t *value) {
    static const LimitInput input = {NULL, limit_prepare, limit_begin, limit_sample, limit_end, limit_invalidate};
    return limit_input_read(&input, value);
}
void HAL_ADC_MspInit(ADC_HandleTypeDef *handle) {
    if (handle->Instance == ADC1) __HAL_RCC_ADC_CLK_ENABLE();
}
void board_init(void) {
    GPIO_InitTypeDef gpio = {0};
    __HAL_RCC_GPIOA_CLK_ENABLE(); __HAL_RCC_GPIOB_CLK_ENABLE();
    gpio.Pin = GPIO_PIN_1; gpio.Mode = GPIO_MODE_INPUT; gpio.Pull = GPIO_PULLDOWN; HAL_GPIO_Init(GPIOA, &gpio);
    gpio.Pin = GPIO_PIN_4; gpio.Mode = GPIO_MODE_OUTPUT_PP; gpio.Pull = GPIO_NOPULL; HAL_GPIO_Init(GPIOA, &gpio);
    gpio.Pin = GPIO_PIN_0; gpio.Mode = GPIO_MODE_ANALOG; HAL_GPIO_Init(GPIOA, &gpio);
    adc_ready = initialize_adc();
    HAL_NVIC_SetPriority(USART2_IRQn, 2, 0); HAL_NVIC_EnableIRQ(USART2_IRQn);
    USART2->CR3 |= USART_CR3_EIE;
    USART2->CR1 |= USART_CR1_RXNEIE_RXFNEIE;
}
static bool initialize_adc(void) {
    /* Keep this board on channel 0, a single 12-bit software conversion. */
    ADC_InitTypeDef config = {0};
    config.ClockPrescaler = ADC_CLOCK_SYNC_PCLK_DIV2;
    config.Resolution = ADC_RESOLUTION_12B;
    config.DataAlign = ADC_DATAALIGN_RIGHT;
    config.ScanConvMode = ADC_SCAN_SEQ_FIXED;
    config.EOCSelection = ADC_EOC_SINGLE_CONV;
    config.NbrOfConversion = 1;
    config.ExternalTrigConv = ADC_SOFTWARE_START;
    config.ExternalTrigConvEdge = ADC_EXTERNALTRIGCONVEDGE_NONE;
    config.Overrun = ADC_OVR_DATA_OVERWRITTEN;
    config.SamplingTimeCommon1 = ADC_SAMPLETIME_160CYCLES_5;
    config.SamplingTimeCommon2 = ADC_SAMPLETIME_160CYCLES_5;
    config.TriggerFrequencyMode = ADC_TRIGGER_FREQ_LOW;
    adc = (ADC_HandleTypeDef){.Instance = ADC1, .Init = config};
    if (HAL_ADC_Init(&adc) != HAL_OK) return false;
    ADC_ChannelConfTypeDef channel = {
        .Channel = ADC_CHANNEL_0, .Rank = ADC_RANK_CHANNEL_NUMBER,
        .SamplingTime = ADC_SAMPLINGTIME_COMMON_1
    };
    if (HAL_ADC_ConfigChannel(&adc, &channel) != HAL_OK) return false;
    return HAL_ADCEx_Calibration_Start(&adc) == HAL_OK;
}

unsigned board_tx_free(void) { return (unsigned)tx_free(&tx); }
uint32_t board_command_time(void) { return command_time; }
