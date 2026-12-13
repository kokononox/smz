/* Host-only UART ordering experiment, not proof of physical cancellation. */
#include "hardware/gpio.h"
#include "hardware/uart.h"
#include "arm_uart_mouse.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

uart_inst_t uart0_storage;
uart_inst_t *const uart0=&uart0_storage;
static char line[256],rx[1024];
static unsigned n,r,w,write_budget,moves,halts;
static bool ack_moves;
uint uart_init(uart_inst_t *u,uint b){(void)u;return b;}
void uart_set_format(uart_inst_t *u,uint d,uint s,uart_parity_t p){(void)u;(void)d;(void)s;(void)p;}
void uart_set_fifo_enabled(uart_inst_t *u,bool b){(void)u;(void)b;}
void gpio_set_function(uint p,uint f){(void)p;(void)f;}
bool calibration_store_sound_get(uint16_t p,uint16_t *a,uint16_t *b){(void)p;(void)a;(void)b;return false;}
static void reply(const char *s){while(*s){assert(w<sizeof(rx));rx[w++]=*s++;}}
bool uart_is_readable(uart_inst_t *u){(void)u;return r<w;}
char uart_getc(uart_inst_t *u){(void)u;return rx[r++];}
bool uart_is_writable(uart_inst_t *u){(void)u;return write_budget>0u;}
void uart_putc_raw(uart_inst_t *u,char c){
    (void)u;assert(write_budget);--write_budget;
    if(c!='\n'){assert(n+1u<sizeof(line));line[n++]=c;return;}
    line[n]=0;n=0;char *p=strchr(line,'|');assert(p);++p;
    if(!strcmp(p,"HVER"))reply("OK|HVER|test|REL=1|ASND=1\n");
    else if(!strncmp(p,"MMOVE|",6)){moves++;if(ack_moves)reply("OK|MMOVE\n");}
    else if(!strcmp(p,"HALT")){halts++;reply("OK|HALT\n");}
    else {fprintf(stderr,"Unexpected frame %s\n",p);assert(0);}
}
static void service(uint32_t now,unsigned budget){uint8_t lane=0;write_budget=budget;arm_uart_mouse_service(now,&lane);}
static void begin(void){
    n=r=w=moves=halts=0;ack_moves=true;arm_uart_mouse_init();
    assert(arm_uart_mouse_probe(0));service(0,1000);service(1,1000);
    assert(arm_uart_mouse_ready()&&!arm_uart_mouse_busy());
}
static void drain(uint32_t now){for(unsigned i=0;i<6;i++)service(now+i,1000);}
static void queue_pair(void){
    assert(arm_uart_mouse_submit_internal("MMOVE|1,0,rel,2",10)==ARM_MOUSE_ACCEPTED);
    assert(arm_uart_mouse_submit_internal("MMOVE|2,0,rel,2",10)==ARM_MOUSE_ACCEPTED);
}
int main(void){
    begin();queue_pair();arm_uart_mouse_release_all(11);arm_uart_mouse_discard_completion();drain(12);
    assert(moves==0 && halts==1 && !arm_uart_mouse_faulted());
    puts("PASS unsent initial and deferred cancelled; HALT sent");
    begin();queue_pair();service(10,1); /* one byte of the first frame already sent */
    arm_uart_mouse_release_all(11);arm_uart_mouse_discard_completion();drain(12);
    assert(moves==1 && halts==1 && !arm_uart_mouse_faulted());
    puts("PASS partial frame completes before HALT; deferred cancelled");
    begin();queue_pair();ack_moves=false;service(10,1000);assert(moves==1);
    service(1511,0); /* timeout has queued an unsent retry of an already-sent frame */
    arm_uart_mouse_release_all(1512);arm_uart_mouse_discard_completion();
    ack_moves=true;drain(1513);
    assert(moves==2 && halts==1 && !arm_uart_mouse_faulted());
    puts("PASS unsent retry is not misidentified as never-sent");
    return 0;
}
