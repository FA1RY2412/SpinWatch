#ifdef RTOS_EXPERIMENT
#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
#include "semphr.h"
#include "rtos_support.h"
#include "text_output.h"
#include "board.h"

static TaskHandle_t high_handle, middle_handle;
static SemaphoreHandle_t resource;
static QueueHandle_t event_queue;
static volatile uint32_t low_releases, idle_before, idle_after;
static void busy_us(uint32_t duration) {
    uint32_t began=rtos_clock_us();
    while((uint32_t)(rtos_clock_us()-began)<duration) __asm volatile("nop");
}
static void pause_output(void) { while(board_tx_free()<512u) vTaskDelay(1); }
static uint32_t idle_runtime(void) {
    TaskStatus_t tasks[4]; uint32_t total;
    UBaseType_t n=uxTaskGetSystemState(tasks,4,&total);
    TaskHandle_t idle=xTaskGetIdleTaskHandle();
    for(UBaseType_t i=0;i<n;i++) if(tasks[i].xHandle==idle) return tasks[i].ulRunTimeCounter;
    return 0;
}
#if RTOS_EXPERIMENT == 1 || RTOS_EXPERIMENT == 2
static uint8_t spi_block[512];
static void high_task(void *unused) {
    (void)unused;
    for(unsigned i=0;i<30;i++) {
        ulTaskNotifyTake(pdTRUE,portMAX_DELAY);
        uint32_t began=rtos_clock_us();
        configASSERT(xSemaphoreTake(resource,portMAX_DELAY)==pdTRUE);
        uint32_t elapsed=rtos_clock_us()-began;
        SectorIO io=board_storage();
        bool read_ok=io.read(io.context,4096,spi_block);
        for(unsigned j=0;j<sizeof(spi_block);j++)
            if(spi_block[j]!=(uint8_t)(i+j)) read_ok=false;
        xSemaphoreGive(resource);
        pause_output();
        text_output("OS_PI mode=%s i=%u wait_us=%lu high_priority=%u readback_ok=%u\r\n",
            RTOS_EXPERIMENT==1?"mutex":"binary",i,(unsigned long)elapsed,
            (unsigned)uxTaskPriorityGet(NULL),read_ok);
    }
    text_output("OS_DONE experiment=priority_inversion n=30\r\n");
    vTaskSuspend(NULL);
}
static void middle_task(void *unused) {
    (void)unused;
    for(;;) { ulTaskNotifyTake(pdTRUE,portMAX_DELAY); busy_us(30000); }
}
static void low_task(void *unused) {
    (void)unused;
    for(unsigned i=0;i<30;i++) {
        xSemaphoreTake(resource,portMAX_DELAY);
        taskENTER_CRITICAL();
        xTaskNotifyGive(high_handle); xTaskNotifyGive(middle_handle);
        taskEXIT_CRITICAL();
        unsigned inherited=(unsigned)uxTaskPriorityGet(NULL);
        for(unsigned j=0;j<sizeof(spi_block);j++) spi_block[j]=(uint8_t)(i+j);
        SectorIO io=board_storage();
        uint32_t began=rtos_clock_us(), timeout=began;
        bool written=io.write(io.context,4096,spi_block);
        int ready=0;
        while(written && ready==0 && (uint32_t)(rtos_clock_us()-timeout)<500000u)
            ready=io.ready(io.context);
        uint32_t io_us=rtos_clock_us()-began;
        xSemaphoreGive(resource);
        pause_output(); text_output("OS_LOW i=%u inherited_priority=%u spi_us=%lu write_ok=%u\r\n",
            i,inherited,(unsigned long)io_us,written && ready==1);
        vTaskDelay(pdMS_TO_TICKS(100));
    }
    vTaskSuspend(NULL);
}
#elif RTOS_EXPERIMENT == 3
__attribute__((noinline)) static void overflow_frame(void) {
    volatile uint8_t frame[384];
    for(unsigned i=0;i<sizeof(frame);i++) frame[i]=(uint8_t)i;
    __asm volatile("" : : "r"(frame) : "memory");
}
static void high_task(void *unused) {
    (void)unused;
    text_output("OS_STACK reserved=256 frame=384 checking=%u before=1\r\n",(unsigned)configCHECK_FOR_STACK_OVERFLOW);
    vTaskDelay(pdMS_TO_TICKS(100));
    overflow_frame();
    taskYIELD();
    text_output("OS_STACK returned_without_hook=1\r\n");
    vTaskSuspend(NULL);
}
#elif RTOS_EXPERIMENT == 4
static void low_task(void *unused) {
    (void)unused;
    for(;;) { ++low_releases; vTaskDelay(1); }
}
static void high_task(void *unused) {
    (void)unused;
    vTaskDelay(pdMS_TO_TICKS(100));
    for(unsigned i=0;i<30;i++) {
        idle_before=idle_runtime(); uint32_t before=low_releases;
        busy_us(50000);
        idle_after=idle_runtime();
        uint32_t low_delta=low_releases-before;
        pause_output();
        text_output("OS_STARVE i=%u busy_us=50000 low_delta=%lu idle_delta_us=%lu\r\n",i,
            (unsigned long)low_delta,(unsigned long)(idle_after-idle_before));
        vTaskDelay(pdMS_TO_TICKS(50));
    }
    text_output("OS_DONE experiment=starvation n=30\r\n");
    vTaskSuspend(NULL);
}
#elif RTOS_EXPERIMENT == 5
static void low_task(void *unused) {
    (void)unused;
    uint32_t value;
    for(;;) {
        ulTaskNotifyTake(pdTRUE,portMAX_DELAY);
        vTaskDelay(pdMS_TO_TICKS(10));
        while(xQueueReceive(event_queue,&value,0)==pdTRUE) {}
    }
}
static void high_task(void *unused) {
    (void)unused;
    uint32_t value=0;
    for(unsigned i=0;i<30;i++) {
        unsigned sent=0,lost=0;
        for(unsigned j=0;j<100;j++) {
            if(xQueueSend(event_queue,&j,0)==pdTRUE) ++sent; else ++lost;
        }
        xTaskNotifyGive(middle_handle);
        uint32_t began=rtos_clock_us();
        BaseType_t result=xQueueSend(event_queue,&value,pdMS_TO_TICKS(5));
        uint32_t waited=rtos_clock_us()-began;
        pause_output(); text_output("OS_QUEUE i=%u sent=%u lost=%u timeout_failed=%u wait_us=%lu\r\n",
            i,sent,lost,result==pdFALSE,(unsigned long)waited);
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    text_output("OS_DONE experiment=queue n=30\r\n");
    vTaskSuspend(NULL);
}
#endif
void rtos_experiment_start(void) {
#if RTOS_EXPERIMENT == 1 || RTOS_EXPERIMENT == 2
    resource=RTOS_EXPERIMENT==1?xSemaphoreCreateMutex():xSemaphoreCreateBinary();
    configASSERT(resource);
    if(RTOS_EXPERIMENT==2) xSemaphoreGive(resource);
    configASSERT(xTaskCreate(high_task,"pi_high",128,NULL,3,&high_handle)==pdPASS);
    configASSERT(xTaskCreate(middle_task,"pi_middle",96,NULL,2,&middle_handle)==pdPASS);
    configASSERT(xTaskCreate(low_task,"pi_low",128,NULL,1,NULL)==pdPASS);
#elif RTOS_EXPERIMENT == 3
    configASSERT(xTaskCreate(high_task,"overflow",64,NULL,3,&high_handle)==pdPASS);
#elif RTOS_EXPERIMENT == 4
    configASSERT(xTaskCreate(high_task,"starve",256,NULL,3,&high_handle)==pdPASS);
    configASSERT(xTaskCreate(low_task,"heartbeat",96,NULL,1,NULL)==pdPASS);
#elif RTOS_EXPERIMENT == 5
    event_queue=xQueueCreate(4,sizeof(uint32_t)); configASSERT(event_queue);
    configASSERT(xTaskCreate(high_task,"producer",128,NULL,3,&high_handle)==pdPASS);
    configASSERT(xTaskCreate(low_task,"consumer",96,NULL,1,&middle_handle)==pdPASS);
#endif
    vTaskStartScheduler();
    configASSERT(0);
}
#endif
