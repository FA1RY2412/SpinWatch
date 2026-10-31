#include "text_output.h"
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
static char output[256]; static unsigned used;
int board_put_char(int c) { assert(used+1<sizeof(output)); output[used++]=(char)c; output[used]=0; return c; }
int main(void) {
    char expected[256];
    snprintf(expected,sizeof(expected),"%s %u %lu %ld %ld %02x %02x", "status",UINT_MAX,ULONG_MAX,LONG_MIN,0l,1u,0x68u);
    text_output("%s %u %lu %ld %ld %02x %02x", "status",UINT_MAX,ULONG_MAX,LONG_MIN,0l,1u,0x68u);
    assert(!strcmp(output,expected));
    used=0;output[0]=0;
    text_output("zero=%u negative=%d positive=%ld\r\n",0u,-1,123l);
    assert(!strcmp(output,"zero=0 negative=-1 positive=123\r\n"));
    puts("text_output: UART integer, string, signed limits and hex formats match libc (HOST)");
    return 0;
}
