"""Run the E7 register driver with controlled SPI flags and a wrapping tick."""
from pathlib import Path
import subprocess
import tempfile

root=Path(__file__).resolve().parents[2]
src=(root/'lab5-e7/firmware/Platform/board_lab3.c').read_text()
driver=src[src.index('static const uint8_t *spi_tx;'):src.index('static void fast(')]
mock=r"""
#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
static struct {uint32_t SR, CR2, DR;} model;
#define SPI1 (&model)
enum {SPI_SR_BSY=1,SPI_SR_RXNE=2,SPI_SR_TXE=4,SPI_SR_OVR=8,SPI_SR_MODF=16,
      SPI_CR2_RXNEIE=32,SPI_CR2_TXEIE=64,SPI_CR2_ERRIE=128};
static uint32_t tick,spi_timeout;
static bool spi_error,cs_high;
static unsigned reset_count;
static uint32_t HAL_GetTick(void){return tick;}
static void board_probe(unsigned pin,bool high){
    assert(pin==8 && !(SPI1->SR & SPI_SR_BSY));cs_high=high;
}
#define __HAL_RCC_SPI1_FORCE_RESET() (++reset_count)
#define __HAL_RCC_SPI1_RELEASE_RESET() (model.SR=0)
"""
test=r"""
int main(void){
 uint8_t tx[]={0x52,0xba},rx[2]={0};
 assert(transfer(tx,rx,2)==-1);
 SPI1_IRQHandler(); assert(!spi_receiving && spi_at==0);
 model.SR=SPI_SR_TXE;SPI1_IRQHandler(); assert(model.DR==tx[0]);
 model.SR=SPI_SR_BSY;SPI1_IRQHandler();assert(spi_at==0);
 model.SR=SPI_SR_RXNE|SPI_SR_TXE;model.DR=17;SPI1_IRQHandler();
 assert(rx[0]==17 && model.DR==tx[1]);
 model.SR=SPI_SR_RXNE|SPI_SR_BSY;model.DR=33;SPI1_IRQHandler();
 assert(rx[1]==33 && transfer(tx,rx,2)==-1 && !(model.CR2 & SPI_IRQS));
 model.SR=0;assert(transfer(tx,rx,2)==1);
 assert(transfer(tx,rx,2)==-1);
 model.SR=SPI_SR_TXE;SPI1_IRQHandler();model.SR=SPI_SR_BSY;
 spi_abort();board_storage_service();assert(!cs_high && !(model.CR2 & SPI_IRQS));
 model.SR=0;board_storage_service();assert(cs_high);
 tick=UINT32_MAX-4;assert(transfer(tx,rx,2)==-1);tick=6;
 assert(transfer(tx,rx,2)==0 && spi_error);
 cs_high=false;model.SR=SPI_SR_BSY;board_storage_service();assert(!cs_high);
 tick+=10;board_storage_service();assert(reset_count==1 && cs_high);
 puts("PASS TXE unavailable, RXNE delayed, TX/RX ordering, BSY after final RX, deferred cancellation, wraparound deadline and stuck-bus reset");
}
"""
with tempfile.TemporaryDirectory() as d:
    source=Path(d)/'spi.c'
    source.write_text(mock+driver+test)
    exe=source.with_suffix('.exe')
    subprocess.run(['gcc','-std=c11','-Werror',str(source),'-o',str(exe)],check=True)
    output=subprocess.check_output([str(exe)],text=True)
    (root/'docs/evidence/lab5-e7/host-registers.log').write_text(output)
    print(output,end='')
