#include "hardware/gpio.h"
#include "hardware/uart.h"
#include "arm_uart_mouse.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
uart_inst_t uart0_storage; uart_inst_t *const uart0=&uart0_storage;
static char line[256],rx[1024];static unsigned n,r,w; static int moves,halts;
uint uart_init(uart_inst_t *u,uint b){(void)u;return b;}
void uart_set_format(uart_inst_t *u,uint d,uint s,uart_parity_t p){(void)u;(void)d;(void)s;(void)p;}
void uart_set_fifo_enabled(uart_inst_t *u,bool b){(void)u;(void)b;}
void gpio_set_function(uint p,uint f){(void)p;(void)f;}
bool calibration_store_sound_get(uint16_t p,uint16_t *a,uint16_t *b){(void)p;(void)a;(void)b;return false;}
static void reply(const char *s){while(*s)rx[w++]=*s++;}
bool uart_is_readable(uart_inst_t *u){(void)u;return r<w;}
char uart_getc(uart_inst_t *u){(void)u;return rx[r++];}
bool uart_is_writable(uart_inst_t *u){(void)u;return true;}
void uart_putc_raw(uart_inst_t *u,char c){(void)u;if(c!='\n'){line[n++]=c;return;}line[n]=0;n=0;char *p=strchr(line,'|');assert(p);++p;
 if(!strcmp(p,"HVER"))reply("OK|HVER|test|REL=1|ASND=1\n");
 else if(!strncmp(p,"MMOVE|",6)){moves++;reply("OK|MMOVE\n");}
 else if(!strcmp(p,"HALT")){halts++;reply("OK|HALT\n");}
 else {fprintf(stderr,"Unexpected frame %s\n",p);assert(0);}}
int main(void){uint8_t lane=0; arm_uart_mouse_init(); assert(arm_uart_mouse_probe(0));
 for(unsigned i=0;i<4;i++){arm_uart_mouse_service(i,&lane);}assert(arm_uart_mouse_ready());
 assert(arm_uart_mouse_submit_internal("MMOVE|1,0,rel,2",10)==ARM_MOUSE_ACCEPTED);
 assert(arm_uart_mouse_submit_internal("MMOVE|2,0,rel,2",10)==ARM_MOUSE_ACCEPTED);
 arm_uart_mouse_release_all(11);arm_uart_mouse_discard_completion();
 for(unsigned i=11;i<20;i++)arm_uart_mouse_service(i,&lane);
 printf("move_frames_after_release=%d halt_frames=%d\n",moves,halts);
 assert(moves==1 && halts==1);return 0;}
