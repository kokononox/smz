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
static bool ack_moves,ack_halts;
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
    else if(!strcmp(p,"HALT")){halts++;if(ack_halts)reply("OK|HALT\n");}
    else {fprintf(stderr,"Unexpected frame %s\n",p);assert(0);}
}
static void service(uint32_t now,unsigned budget){uint8_t lane=0;write_budget=budget;arm_uart_mouse_service(now,&lane);}
static void begin(void){
    n=r=w=moves=halts=0;ack_moves=ack_halts=true;arm_uart_mouse_init();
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
    puts("PASS unsent first frame and deferred frame cancelled");

    begin();queue_pair();service(10,1);ack_moves=false;
    arm_uart_mouse_release_all(11);arm_uart_mouse_discard_completion();
    assert(arm_uart_mouse_releasing());reply("OK|MMOVE\n");service(11,0);
    assert(arm_uart_mouse_releasing() && !arm_uart_mouse_faulted());
    drain(12);assert(moves==1 && halts==1 && !arm_uart_mouse_faulted());
    puts("PASS partial frame finishes, HALT follows without move ACK");

    begin();queue_pair();ack_moves=false;service(10,1000);assert(moves==1);
    service(1511,0); /* a retry was queued but no retry byte sent */
    arm_uart_mouse_release_all(1512);arm_uart_mouse_discard_completion();
    reply("OK|MMOVE\n");drain(1513);
    assert(moves==1 && halts==1 && !arm_uart_mouse_faulted());
    puts("PASS unsent retry dropped; late move ACK ignored");

    begin();queue_pair();ack_moves=false;service(10,1000);assert(moves==1);
    arm_uart_mouse_release_all(11);arm_uart_mouse_discard_completion();drain(12);
    assert(moves==1 && halts==1 && !arm_uart_mouse_faulted());
    puts("PASS HALT sent without waiting for missing move ACK");

    begin();queue_pair();ack_moves=false;service(10,1000);
    arm_uart_mouse_release_all(11);arm_uart_mouse_discard_completion();
    reply("OK|HALT\n");service(12,0); /* HALT still unsent */
    assert(arm_uart_mouse_releasing() && !arm_uart_mouse_faulted());
    drain(13);assert(halts==1 && !arm_uart_mouse_releasing());
    puts("PASS stale HALT reply cannot confirm unsent HALT");

    begin();queue_pair();ack_moves=false;ack_halts=false;service(10,1000);
    arm_uart_mouse_release_all(11);arm_uart_mouse_discard_completion();service(12,1000);
    reply("ERR|ABORTED|MCLICK\n");service(13,1000);
    assert(arm_uart_mouse_releasing() && !arm_uart_mouse_faulted());
    reply("OK|HALT\n");service(14,1000);assert(!arm_uart_mouse_releasing());
    puts("PASS aborted action response does not confirm HALT");

    begin();queue_pair();ack_moves=false;service(10,1000);
    service(1511,0);service(1512,1); /* retry has begun: cannot retract it */
    arm_uart_mouse_release_all(1513);arm_uart_mouse_discard_completion();drain(1514);
    assert(moves==2 && halts==1 && !arm_uart_mouse_faulted());
    puts("PASS limitation: partial retry can execute before HALT");

    begin();queue_pair();ack_moves=false;ack_halts=false;service(10,1000);
    arm_uart_mouse_release_all(11);arm_uart_mouse_discard_completion();
    service(12,1000);service(1512,1000);service(1513,1000);
    service(3013,1000);service(3014,1000);service(4514,1000);
    assert(arm_uart_mouse_faulted());
    puts("PASS missing HALT ACK ends in fault, not confirmed release");

    begin();queue_pair();service(10,1);arm_uart_mouse_release_all(11);
    arm_uart_mouse_discard_completion();service(1511,0);
    assert(arm_uart_mouse_faulted() && halts==0);
    puts("PASS stalled partial transmission reports fault without false halt");
    return 0;
}
