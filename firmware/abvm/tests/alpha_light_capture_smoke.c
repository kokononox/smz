#include <assert.h>
#include <stdio.h>
#include "light_sensor.h"
#include "hardware/i2c.h"
#include "hardware/gpio.h"
i2c_inst_t test_i2c0;
static unsigned primary=150u, secondary=240u;
uint i2c_init(i2c_inst_t *i, uint b){(void)i;return b;}
int i2c_write_timeout_us(i2c_inst_t *i,uint8_t a,const uint8_t *s,size_t n,bool z,uint t){(void)i;(void)a;(void)s;(void)z;(void)t;return (int)n;}
int i2c_read_timeout_us(i2c_inst_t *i,uint8_t a,uint8_t *d,size_t n,bool z,uint t){(void)i;(void)z;(void)t;if(n!=2)return -1;unsigned x=a==0x23u?primary:secondary;d[0]=(uint8_t)(x>>8);d[1]=(uint8_t)x;return 2;}
void gpio_set_function(uint p,uint f){(void)p;(void)f;}
void gpio_pull_up(uint p){(void)p;}
int abvm_constant(const AbvmVm *v,uint16_t i,uint8_t k,const uint8_t **p,uint32_t *n){(void)v;(void)i;(void)k;(void)p;(void)n;return 0;}
int abvm_light_detected(AbvmVm *v,uint8_t l,uint16_t c,uint32_t n){(void)v;(void)l;(void)c;(void)n;return 0;}
int main(void){
 AbvmVm vm={0}; LightCalibrationResult r;
 light_sensor_init(0);light_sensor_service(&vm,130);
 assert(light_sensor_pair_calibration_start(5000,131));
 light_sensor_service(&vm,5131); /* one fresh sample, but no 5 s coverage */
 assert(light_sensor_calibration_take(&r)&&!r.valid);
 assert(light_sensor_pair_calibration_start(5000,5132));
 for(uint32_t t=5261;t<10132;t+=130){
   primary=(t/130)%2?150u:152u;secondary=(t/130)%2?237u:243u;
   light_sensor_service(&vm,t);
 }
 light_sensor_service(&vm,10132);
 assert(light_sensor_calibration_take(&r)&&r.valid&&r.samples>=8);
 assert(r.automatic_primary_tolerance_tenths==20u);
 assert(r.automatic_secondary_tolerance_tenths>20u);
 assert(light_sensor_pair_calibration_start(5000,10133));
 for(uint32_t t=10261;t<11500;t+=130)light_sensor_service(&vm,t);
 for(uint32_t t=13061;t<15133;t+=130)light_sensor_service(&vm,t);
 light_sensor_service(&vm,15133);
 assert(light_sensor_calibration_take(&r)&&!r.valid);
 puts("Alpha physical capture: independent noise and sparse/gapped rejection passed");
 return 0;
}
