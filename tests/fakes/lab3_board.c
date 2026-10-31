#include "board.h"
#include "main.h"
#include <string.h>
static uint8_t disk[288][512];
static bool initialized;
uint32_t board_micros(void) { return HAL_GetTick()*1000u; }
void board_clock_init(void) { }
uint32_t board_button_time(void) { return board_micros(); }
uint32_t board_command_time(void) { return board_micros(); }
void board_probe(unsigned pin,bool value) { (void)pin;(void)value; }
uint32_t board_stack_used(void) { return 0; }
uint32_t board_heap_peak(void) { return 0; }
bool board_storage_init(void) { if(!initialized) { memset(disk,255,sizeof(disk)); initialized=true; } return true; }
static bool read_block(void *ctx,uint32_t lba,uint8_t *b) {
    (void)ctx;if(lba>=288)return false;memcpy(b,disk[lba],512);return true;
}
static bool write_block(void *ctx,uint32_t lba,const uint8_t *b) {
    (void)ctx;if(lba>=288)return false;memcpy(disk[lba],b,512);return true;
}
static int ready(void *ctx) { (void)ctx;return 1; }
SectorIO board_storage(void) { return (SectorIO){0,read_block,write_block,ready}; }
