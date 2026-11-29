#include "text_output.h"
#include "board.h"
#include <stdarg.h>
#include <limits.h>
#ifdef SPINWATCH_RTOS
#include "rtos_support.h"
#endif
static void number(unsigned long value, unsigned base, unsigned width) {
    char digits[sizeof(unsigned long)*CHAR_BIT];
    unsigned n=0;
    do {
        unsigned digit=(unsigned)(value%base);
        digits[n++]=(char)(digit<10?'0'+digit:'a'+digit-10);
        value/=base;
    } while(value);
    while(width>n) { board_put_char('0'); --width; }
    while(n) board_put_char(digits[--n]);
}
void text_output(const char *format, ...) {
#ifdef SPINWATCH_RTOS
    rtos_output_lock(format);
#endif
    va_list args; va_start(args,format);
    while(*format) {
        if(*format++!='%') { board_put_char(format[-1]); continue; }
        unsigned width=0;
        if(*format=='0' && format[1]=='2') { width=2; format+=2; }
        bool wide=*format=='l'; if(wide) ++format;
        switch(*format++) {
        case 's': {
            const char *s=va_arg(args,const char *);
            while(*s) board_put_char(*s++);
            break;
        }
        case 'd': {
            long value=wide?va_arg(args,long):va_arg(args,int);
            if(value<0) board_put_char('-');
            number(value<0?0ul-(unsigned long)value:(unsigned long)value,10,width);
            break;
        }
        case 'u': case 'x': {
            unsigned long value=wide?va_arg(args,unsigned long):va_arg(args,unsigned);
            number(value,format[-1]=='x'?16:10,width);
            break;
        }
        default: board_put_char('?'); break;
        }
    }
    va_end(args);
#ifdef SPINWATCH_RTOS
    rtos_output_unlock();
#endif
}
