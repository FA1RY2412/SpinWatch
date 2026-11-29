#include "i2c_session.h"
static BusResult validate(I2cOperations *o, uint8_t address, const void *p, size_t n, size_t max) {
    if (!o || !o->start || !o->send || !o->receive || !o->stop || !o->finish || !p || !n || n > max || address > 127u) return BUS_ERROR;
    return BUS_OK;
}
BusResult i2c_register_read(I2cOperations *o, uint8_t address, uint8_t reg, uint8_t *data, size_t n) {
    BusResult r = validate(o,address,data,n,255); if (r != BUS_OK) return r;
    r=o->start(o->context,address,1,false);
    if(r==BUS_OK) r=o->send(o->context,reg);
    if(r==BUS_OK) r=o->stop(o->context);
    if(r==BUS_OK) r=o->start(o->context,address,n,true);
    for(size_t i=0;r==BUS_OK && i<n;i++) r=o->receive(o->context,&data[i]);
    if(r==BUS_OK) r=o->stop(o->context);
    o->finish(o->context,r); return r;
}
BusResult i2c_register_write(I2cOperations *o, uint8_t address, uint8_t reg, const uint8_t *data, size_t n) {
    BusResult r=validate(o,address,data,n,254); if(r!=BUS_OK) return r;
    r=o->start(o->context,address,n+1,false);
    if(r==BUS_OK) r=o->send(o->context,reg);
    for(size_t i=0;r==BUS_OK && i<n;i++) r=o->send(o->context,data[i]);
    if(r==BUS_OK) r=o->stop(o->context);
    o->finish(o->context,r); return r;
}
