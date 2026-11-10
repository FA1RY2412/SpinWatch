#include "limit_input.h"
#include <assert.h>
#include <stdio.h>
typedef struct { int fail, prepare, begin, sample, end, invalid; uint16_t value; } Fake;
static bool prep(void *p) { Fake *f=p; f->prepare++; return f->fail!=1; }
static bool begin(void *p) { Fake *f=p; f->begin++; return f->fail!=2; }
static bool sample(void *p,uint16_t *v) { Fake *f=p; f->sample++; *v=f->value; return f->fail!=3; }
static bool end(void *p) { Fake *f=p; f->end++; return f->fail!=4; }
static void invalid(void *p) { ((Fake *)p)->invalid++; }
int main(void) {
    Fake f={.value=4095}; LimitInput in={&f,prep,begin,sample,end,invalid}; uint16_t out=123;
    assert(limit_input_read(&in,&out) && out==4095 && f.end==1 && !f.invalid);
    for (int fail=1;fail<=4;fail++) {
        f=(Fake){.fail=fail,.value=1024}; out=123;
        assert(!limit_input_read(&in,&out) && out==123 && f.invalid==1);
        assert(f.end==(fail==1?0:1));
        assert(f.sample==(fail>=3?1:0));
    }
    f=(Fake){.value=4096}; out=123;
    assert(!limit_input_read(&in,&out) && out==123 && f.invalid==1 && f.end==1);
    f=(Fake){.value=0}; assert(limit_input_read(&in,&out) && out==0);
    assert(!limit_input_read(&in,NULL));
    puts("limit input: guarded publication, failure cleanup and retry passed");
}
