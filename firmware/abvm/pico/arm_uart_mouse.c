
#include "arm_uart_mouse.h"
#include <stdio.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include "hardware/gpio.h"
#include "hardware/uart.h"
#include "calibration_store.h"

/* Historical host-only flag retained for compatibility; cancellation is now
 * implemented directly in release_all on this experimental branch. */
#ifndef ABVM_ALPHA_UART_CANCEL_UNSENT_LAB
#define ABVM_ALPHA_UART_CANCEL_UNSENT_LAB 0
#endif
#if ABVM_ALPHA_UART_CANCEL_UNSENT_LAB && (!defined(ABVM_HOST_ONLY_TEST) || !ABVM_HOST_ONLY_TEST)
#error "UART cancel-unsent experiment requires host-only test"
#endif

#define ARM_UART uart0
#define ARM_UART_BAUD 57600u
#define ARM_UART_TX_PIN 16u
#define ARM_UART_RX_PIN 17u
#define ARM_ACK_TIMEOUT_MS 1500u
#define ARM_LINE_MAX 96u
#define ARM_FRAME_MAX 96u
#define ARM_RETRY_MAX 2u
#define ARM_LIVE_LANE 0xffu
#define ARM_INTERNAL_LANE 0xfeu
#define HUMAN_SCREEN_DEFAULT_W 1920
#define HUMAN_SCREEN_DEFAULT_H 1080
#define HUMAN_PATH_MAX_STEPS 96u
#define HUMAN_PATH_MIN_STEPS 16u
#define HUMAN_REPORT_MAX_DISTANCE_SQ 9u
#define HUMAN_SUBSTEP_INTERVAL_MS 2u

typedef enum ArmState { ARM_IDLE, ARM_PROBE, ARM_MOVE, ARM_SOUND_ARM, ARM_SOUND_CANCEL, ARM_SOUND_CAL, ARM_HALT, ARM_FAULT } ArmState;
typedef enum HumanPathPhase {
    HUMAN_PATH_IDLE = 0,
    HUMAN_PATH_BEFORE,
    HUMAN_PATH_MOVE,
    HUMAN_PATH_CORRECT,
    HUMAN_PATH_AFTER,
} HumanPathPhase;
typedef enum HumanBehaviorMode {
    HUMAN_MODE_FOCUSED = 0,
    HUMAN_MODE_NORMAL,
    HUMAN_MODE_IDLE,
    HUMAN_MODE_FATIGUED,
} HumanBehaviorMode;
typedef struct HumanPersonalProfile {
    bool enabled;
    uint16_t pause_p50_ms, pause_p90_ms;
    uint8_t turn_p50_deg, turn_p90_deg, long_pct;
} HumanPersonalProfile;
typedef struct HumanPath {
    HumanPathPhase phase;
    uint8_t lane;
    uint16_t steps, step, correction_steps;
    uint16_t second_leg_steps;
    int32_t start_x, start_y, target_x, target_y;
    int32_t leg_x, leg_y;
    int32_t control1_x, control1_y, control2_x, control2_y;
    int32_t second_leg_x, second_leg_y, second_leg_curve;
    int32_t last_x, last_y;
    uint32_t next_due;
    uint16_t step_delay_ms, after_ms;
    uint16_t mid_pause_ms, mid_pause_step;
    bool second_leg_pending;
    /* v3.3 hand-motion fields */
    uint32_t progress_q16;     /* jittered progress along the leg */
    uint32_t pending_progress_q16;
    uint16_t pending_step;
    int32_t pending_x, pending_y;
    bool point_pending;
    uint16_t leg_distance;     /* px, for per-tick cap and wander scale */
    int32_t norm_x, norm_y;    /* leg normal, q15 */
    uint16_t wander_amp;       /* px lateral tremor amplitude, 0 disables */
    uint16_t wander_cycles_q8; /* tremor cycles across the leg, q8 */
    uint32_t wander_phase;     /* q16 start phase */
    uint16_t warmup_steps;     /* slower opening steps after a long idle */
    uint8_t flick_chance;      /* percent chance of a short velocity burst */
    uint8_t flick_left;        /* remaining burst steps */
    /* Opt-in speed controls: pace actual emitted deltas, not straight distance. */
    uint16_t speed_target, speed_cap;
    uint8_t speed_mode, profile_source;
    bool paced_pending;
    char paced_command[40];
    uint32_t speed_started, speed_last_sent, speed_path_milli, speed_reports;
    uint32_t speed_pauses, speed_before, speed_after, speed_idle;
} HumanPath;
static ArmState state;
static char tx[ARM_FRAME_MAX];
static char pending_payload[ARM_FRAME_MAX];
static uint8_t tx_len, tx_pos, retry_count;
static char rx[ARM_LINE_MAX];
static uint8_t rx_len, lane, completion_lane, deferred_lane;
static bool completion_pending, deferred_mouse_pending, halt_pending;
/* A stop superseded a motion transaction; its late reply is not HALT. */
static bool halt_supersedes_move;
static char deferred_mouse[ARM_FRAME_MAX];
static bool live_reply_pending;
static char live_reply[ARM_LINE_MAX];
static uint32_t deadline, prng = 0x6d2b79f5u;
static char fault_text[ARM_LINE_MAX];
static char arm_version[24] = "unknown";
static bool arm_ready;
static bool sound_pending, sound_active, sound_event_pending, sound_event_detected;
static bool sound_result_latched;
static uint16_t sound_profile, sound_threshold, sound_minimum, sound_peak;
static bool sound_uses_calibration;
static uint16_t calibration_average, calibration_peak;
static bool calibration_result_pending;
static uint32_t sound_deadline;
static bool host_usb_seen;
static ArmHostUsbState host_usb_state;
static HumanPath human_path;
static int32_t human_screen_w = HUMAN_SCREEN_DEFAULT_W;
static int32_t human_screen_h = HUMAN_SCREEN_DEFAULT_H;
static int32_t human_virtual_x = HUMAN_SCREEN_DEFAULT_W / 2;
static int32_t human_virtual_y = HUMAN_SCREEN_DEFAULT_H / 2;
static int32_t human_soft_margin_x, human_soft_margin_y;
static bool human_display_configured, human_soft_boundary;
static uint16_t human_moves_since_idle;
static uint16_t human_next_idle;
static uint32_t human_last_speed = 1050u;
static int32_t human_last_curve = 30;
static int32_t human_last_side = 1;
static HumanBehaviorMode human_mode = HUMAN_MODE_NORMAL;
static uint16_t human_mode_moves_left;
static uint32_t human_move_serial;
static bool human_boot_mixed;
static uint8_t human_turn_p90_deg = 18u;
static int8_t human_side_lock;
static int32_t human_leg_curve_min, human_leg_curve_max;
/* v3.3: leg-join continuity and post-idle warm-up state */
static int32_t human_exit_x, human_exit_y;
static uint32_t human_exit_distance;
static bool human_leg_continue;
static uint32_t human_last_move_end;

static bool reached(uint32_t now, uint32_t due) { return (int32_t)(now - due) >= 0; }
static uint32_t random_next(void) {
    uint32_t x = prng;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    return prng = x;
}
static uint32_t random_range_u32(uint32_t low, uint32_t high);
static int32_t clamp_i32(int32_t value, int32_t low, int32_t high);
static void human_mix_boot_entropy(uint32_t now) {
    if (human_boot_mixed) return;
    /* First-use time is board-local and naturally varies with USB enumeration,
     * calibration and the user's launch timing.  No host cursor or OS state is
     * read, and a non-zero fallback keeps xorshift valid. */
    prng ^= now * 0x9e3779b9u + 0x85ebca6bu;
    if (!prng) prng = 0x6d2b79f5u;
    human_boot_mixed = true;
}
static HumanBehaviorMode human_refresh_mode(bool personalized,
                                             uint8_t long_pct) {
    if (human_mode_moves_left) {
        --human_mode_moves_left;
        return human_mode;
    }
    uint32_t roll = random_next() % 100u;
    uint32_t focused_end=18u,normal_end=70u,idle_end=86u;
    if(personalized) {
        focused_end=(uint32_t)clamp_i32(20-(int32_t)long_pct/10,12,20);
        normal_end=(uint32_t)clamp_i32(72-(int32_t)long_pct/12,62,72);
        idle_end=(uint32_t)clamp_i32(88-(int32_t)long_pct/25,82,88);
    }
    human_mode = roll < focused_end ? HUMAN_MODE_FOCUSED :
                 roll < normal_end ? HUMAN_MODE_NORMAL :
                 roll < idle_end ? HUMAN_MODE_IDLE : HUMAN_MODE_FATIGUED;
    /* This move plus 5..17 remaining moves gives a 6..18 move state run. */
    human_mode_moves_left = (uint16_t)random_range_u32(5u, 17u);
    return human_mode;
}
static uint32_t human_mode_sample(uint32_t low, uint32_t high,
                                  HumanBehaviorMode mode) {
    if (high <= low) return low;
    uint32_t span = high - low;
    if (mode == HUMAN_MODE_FOCUSED)
        high = low + (span * 2u) / 3u;
    else if (mode == HUMAN_MODE_IDLE)
        low += span / 4u;
    else if (mode == HUMAN_MODE_FATIGUED)
        low += span / 2u;
    return random_range_u32(low, high);
}
static uint16_t read_u16_le(const uint8_t *p) {
    return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));
}
static uint32_t read_u32_le(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static uint32_t game_elapsed_ms;
void arm_uart_mouse_set_game_elapsed(uint32_t elapsed_ms) { game_elapsed_ms=elapsed_ms; }
static bool json_int(const uint8_t *data, uint32_t size, const char *key, int32_t *out) {
    char pattern[24];
    int n = snprintf(pattern, sizeof(pattern), "\"%s\":", key);
    if (n <= 0 || (size_t)n >= sizeof(pattern)) return false;
    for (uint32_t i = 0; i + (uint32_t)n < size; ++i) {
        if (memcmp(data + i, pattern, (size_t)n)) continue;
        uint32_t p = i + (uint32_t)n; bool neg = false;
        if (p < size && data[p] == '-') { neg = true; ++p; }
        if (p >= size || data[p] < '0' || data[p] > '9') return false;
        int32_t value = 0;
        while (p < size && data[p] >= '0' && data[p] <= '9') {
            int32_t digit=(int32_t)(data[p++] - '0');
            if (value > (INT32_MAX-digit)/10) return false;
            value = value * 10 + digit;
        }
        *out = neg ? -value : value; return true;
    }
    return false;
}
static int32_t json_int_or(const uint8_t *data, uint32_t size,
                           const char *key, int32_t fallback) {
    int32_t value;
    return json_int(data, size, key, &value) ? value : fallback;
}
static int32_t clamp_i32(int32_t value, int32_t low, int32_t high) {
    if (value < low) return low;
    if (value > high) return high;
    return value;
}
static int32_t soft_steer_axis(int32_t current,int32_t proposed,
                               int32_t limit,int32_t margin) {
    proposed=clamp_i32(proposed,0,limit-1);
    if(!human_soft_boundary||margin<=0)return proposed;
    int32_t low=margin,high=limit-1-margin;
    if(low>=high)return limit/2;
    uint32_t jitter_max=(uint32_t)(margin/3);
    int32_t jitter=(int32_t)(jitter_max?
        random_next()%(jitter_max+1u):0u);
    if(proposed<low) {
        int32_t penetration=low-proposed;
        return clamp_i32(low+penetration+jitter,low,high);
    }
    if(proposed>high) {
        int32_t penetration=proposed-high;
        return clamp_i32(high-penetration-jitter,low,high);
    }
    if(current<low&&proposed<=current)
        return clamp_i32(low+(low-current)+jitter,low,high);
    if(current>high&&proposed>=current)
        return clamp_i32(high-(current-high)-jitter,low,high);
    return proposed;
}
static uint32_t random_range_u32(uint32_t low, uint32_t high) {
    if (high <= low) return low;
    return low + random_next() % (high - low + 1u);
}
static uint32_t random_triangular_u32(uint32_t maximum) {
    if (!maximum) return 0u;
    return ((random_next() % (maximum + 1u)) +
            (random_next() % (maximum + 1u))) / 2u;
}
static uint32_t integer_log2_u32(uint32_t value) {
    uint32_t result = 0u;
    while (value > 1u) { value >>= 1; ++result; }
    return result;
}
static bool json_hand_signature(const uint8_t *data, uint32_t size,
                                uint32_t *signature, uint16_t *tempo_ms) {
    int32_t compact_signature, compact_tempo;
    if (json_int(data,size,"handSignature",&compact_signature) &&
        json_int(data,size,"handTempoMs",&compact_tempo) &&
        compact_signature>=0 && compact_signature<=65535 &&
        compact_tempo>=2 && compact_tempo<=20) {
        *signature=(uint32_t)compact_signature;
        *tempo_ms=(uint16_t)compact_tempo;
        return true;
    }
    static const char marker[] = "\"handSample\":\"";
    const uint32_t marker_size = (uint32_t)(sizeof(marker) - 1u);
    for (uint32_t i = 0; i + marker_size < size; ++i) {
        if (memcmp(data + i, marker, marker_size)) continue;
        uint32_t p = i + marker_size, hash = 2166136261u;
        uint32_t total_dt = 0u, samples = 0u;
        uint8_t pipes = 0u;
        while (p < size && data[p] != '"') {
            uint8_t c = data[p++];
            hash = (hash ^ c) * 16777619u;
            if (c == '|') { ++pipes; continue; }
            if (pipes < 3u || c < '0' || c > '9') continue;
            uint32_t value = (uint32_t)(c - '0');
            while (p < size && data[p] >= '0' && data[p] <= '9')
                value = value * 10u + (uint32_t)(data[p++] - '0');
            if (p < size && data[p] == ',') {
                total_dt += value > 100u ? 100u : value;
                ++samples;
                while (p < size && data[p] != ';' && data[p] != '"') ++p;
            }
        }
        if (!samples) return false;
        *signature = hash;
        uint32_t average = total_dt / samples;
        *tempo_ms = (uint16_t)clamp_i32((int32_t)average, 2, 20);
        return true;
    }
    return false;
}
static HumanPersonalProfile human_personal_profile(
    const uint8_t *data,uint32_t size) {
    HumanPersonalProfile p={0};
    if(json_int_or(data,size,"handProfileV2",0)!=1)return p;
    p.enabled=true;
    p.pause_p50_ms=(uint16_t)clamp_i32(
        json_int_or(data,size,"handPauseP50Ms",0),0,30000);
    p.pause_p90_ms=(uint16_t)clamp_i32(
        json_int_or(data,size,"handPauseP90Ms",p.pause_p50_ms),0,30000);
    if(p.pause_p90_ms<p.pause_p50_ms)p.pause_p90_ms=p.pause_p50_ms;
    p.turn_p50_deg=(uint8_t)clamp_i32(
        json_int_or(data,size,"handTurnP50Deg",8),0,90);
    p.turn_p90_deg=(uint8_t)clamp_i32(
        json_int_or(data,size,"handTurnP90Deg",18),0,90);
    if(p.turn_p90_deg<p.turn_p50_deg)p.turn_p90_deg=p.turn_p50_deg;
    p.long_pct=(uint8_t)clamp_i32(
        json_int_or(data,size,"handLongPct",35),0,100);
    return p;
}
static uint32_t human_personal_pause(uint32_t low,uint32_t high,
    HumanBehaviorMode mode,const HumanPersonalProfile *profile) {
    uint32_t sampled=human_mode_sample(low,high,mode);
    if(!profile||!profile->enabled||!profile->pause_p50_ms)return sampled;
    uint32_t target=profile->pause_p50_ms;
    if(mode==HUMAN_MODE_FOCUSED)target=target*3u/4u;
    else if(mode==HUMAN_MODE_IDLE)
        target=(profile->pause_p50_ms+profile->pause_p90_ms)/2u;
    else if(mode==HUMAN_MODE_FATIGUED)target=profile->pause_p90_ms;
    target=(uint32_t)clamp_i32((int32_t)target,(int32_t)low,(int32_t)high);
    return (sampled*2u+target)/3u;
}
static uint32_t isqrt_u32(uint32_t value) {
    uint32_t result = 0u;
    uint32_t bit = 1u << 30;
    while (bit > value) bit >>= 2;
    while (bit) {
        if (value >= result + bit) {
            value -= result + bit;
            result = (result >> 1) + bit;
        } else result >>= 1;
        bit >>= 2;
    }
    return result;
}
static int32_t q16_cubic(int32_t end,int32_t control1,int32_t control2,
                         uint32_t t) {
    uint32_t u = 65536u - t;
    int64_t value = (int64_t)3u*u*u*t*control1+
                    (int64_t)3u*u*t*t*control2+
                    (int64_t)t*t*t*end;
    return (int32_t)(value >> 48);
}
static uint32_t ease_q16(uint32_t t) {
    uint64_t t2 = ((uint64_t)t * t) >> 16;
    return (uint32_t)((t2 * (196608u - 2u * t)) >> 16);
}
static uint32_t smooth_q16(uint16_t step, uint16_t steps) {
    return ease_q16(((uint32_t)step << 16) / steps);
}
static uint32_t human_curve_height_per_mille(int32_t curve_pct) {
    int32_t curve=clamp_i32(curve_pct,0,200);
    /* The editor defines 100 as the beginning of authored curvature, not a
     * 31%-of-distance bow. Preserve deliberate deep/circular ranges while
     * keeping ordinary 100..139 motion subtle. */
    if(curve<=100)return 5u+(uint32_t)curve*15u/100u;          /* 0.5..2% */
    if(curve<=139)return 20u+(uint32_t)(curve-100)*40u/39u;   /* 2..6% */
    if(curve<=169)return 60u+(uint32_t)(curve-140)*90u/29u;   /* 6..15% */
    if(curve<=189)return 150u+(uint32_t)(curve-170)*150u/19u; /* 15..30% */
    return 300u+(uint32_t)(curve-190)*200u/10u;               /* 30..50% */
}
static void human_leg(int32_t end_x, int32_t end_y, uint16_t steps,
                      int32_t curve_pct) {
    int64_t distance2 = (int64_t)end_x * end_x + (int64_t)end_y * end_y;
    uint32_t distance = isqrt_u32(
        distance2 > UINT32_MAX ? UINT32_MAX : (uint32_t)distance2);
    int32_t range_min=clamp_i32(human_leg_curve_min,0,200);
    int32_t range_max=clamp_i32(human_leg_curve_max,range_min,200);
    int32_t span=range_max-range_min;
    int32_t window=span>0?clamp_i32(span/3,2,24):0;
    int32_t sample_min=clamp_i32(curve_pct-window,range_min,range_max);
    int32_t sample_max=clamp_i32(curve_pct+window,range_min,range_max);
    if(sample_max<sample_min)sample_max=sample_min;
    int32_t curve1=(int32_t)random_range_u32(
        (uint32_t)sample_min,(uint32_t)sample_max);
    int32_t curve2=(int32_t)random_range_u32(
        (uint32_t)sample_min,(uint32_t)sample_max);
    if(curve1==curve2&&sample_max>sample_min)
        curve2=curve1<sample_max?curve1+1:curve1-1;
    int32_t height1=(int32_t)((distance*
        human_curve_height_per_mille(curve1))/1000u);
    int32_t height2=(int32_t)((distance*
        human_curve_height_per_mille(curve2))/1000u);
    if(height1<2&&distance>20u)height1=2;
    if(height2<2&&distance>20u)height2=2;
    int32_t side;
    if(human_side_lock)side=human_side_lock;
    else {
        uint32_t side_persist=(uint32_t)clamp_i32(
            84-(int32_t)human_turn_p90_deg,55,82);
        if ((random_next() % 100u) < side_persist) side = human_last_side;
        else side = -human_last_side;
    }
    human_last_side = side;
    int32_t perpendicular1_x=distance?
        (int32_t)((-(int64_t)end_y*height1*side)/distance):0;
    int32_t perpendicular1_y=distance?
        (int32_t)(((int64_t)end_x*height1*side)/distance):0;
    int32_t perpendicular2_x=distance?
        (int32_t)((-(int64_t)end_y*height2*side)/distance):0;
    int32_t perpendicular2_y=distance?
        (int32_t)(((int64_t)end_x*height2*side)/distance):0;
    human_path.leg_x = end_x;
    human_path.leg_y = end_y;
    human_path.control1_x=end_x/3+perpendicular1_x;
    human_path.control1_y=end_y/3+perpendicular1_y;
    human_path.control2_x=end_x*2/3+perpendicular2_x;
    human_path.control2_y=end_y*2/3+perpendicular2_y;
    if(human_soft_boundary) {
        int32_t global1_x=human_virtual_x+human_path.control1_x;
        int32_t global1_y=human_virtual_y+human_path.control1_y;
        int32_t global2_x=human_virtual_x+human_path.control2_x;
        int32_t global2_y=human_virtual_y+human_path.control2_y;
        human_path.control1_x=clamp_i32(global1_x,human_soft_margin_x,
            human_screen_w-1-human_soft_margin_x)-human_virtual_x;
        human_path.control1_y=clamp_i32(global1_y,human_soft_margin_y,
            human_screen_h-1-human_soft_margin_y)-human_virtual_y;
        human_path.control2_x=clamp_i32(global2_x,human_soft_margin_x,
            human_screen_w-1-human_soft_margin_x)-human_virtual_x;
        human_path.control2_y=clamp_i32(global2_y,human_soft_margin_y,
            human_screen_h-1-human_soft_margin_y)-human_virtual_y;
    }
    human_path.leg_distance=(uint16_t)(distance>65535u?65535u:distance);
    human_path.norm_x=distance?
        (int32_t)((-(int64_t)end_y*32768)/(int32_t)distance):0;
    human_path.norm_y=distance?
        (int32_t)(((int64_t)end_x*32768)/(int32_t)distance):0;
    if(human_leg_continue&&(human_exit_x||human_exit_y)&&
       human_exit_distance){
        if(human_side_lock){
            /* Circular mode owns both legs of one coherent arc: make the
             * waypoint join exactly C1 so the rotation never kinks. */
            int64_t scale=((int64_t)distance<<16)/
                          (3*(int64_t)human_exit_distance);
            human_path.control1_x=(int32_t)((human_exit_x*scale)>>16);
            human_path.control1_y=(int32_t)((human_exit_y*scale)>>16);
        } else {
            /* C1-ish join: pull the entry control toward the previous leg's
             * exit tangent so waypoint joins stop producing sharp kinks. */
            int32_t blend_x=human_exit_x/5,blend_y=human_exit_y/5;
            int32_t cap=(int32_t)(distance/8u+1u);
            blend_x=clamp_i32(blend_x,-cap,cap);
            blend_y=clamp_i32(blend_y,-cap,cap);
            human_path.control1_x+=blend_x;
            human_path.control1_y+=blend_y;
        }
    }
    human_leg_continue=false;
    human_exit_x=human_path.leg_x-human_path.control2_x;
    human_exit_y=human_path.leg_y-human_path.control2_y;
    human_exit_distance=distance?distance:1u;
    human_path.progress_q16=0u;
    human_path.pending_progress_q16=0u;
    human_path.pending_step=0u;
    human_path.pending_x=human_path.pending_y=0;
    human_path.point_pending=false;
    human_path.flick_left=0u;
    human_path.last_x = human_path.last_y = 0;
    human_path.steps = steps;
    human_path.step = 0u;
}
static void human_cap_report(int32_t dx,int32_t dy,int32_t *out_x,
                             int32_t *out_y) {
    int32_t best_x=0,best_y=0;
    int64_t best_dot=0,best_norm=1;
    for(int32_t x=-3;x<=3;++x)for(int32_t y=-3;y<=3;++y){
        int32_t norm=x*x+y*y;
        if(!norm||(uint32_t)norm>HUMAN_REPORT_MAX_DISTANCE_SQ)continue;
        int64_t dot=(int64_t)dx*x+(int64_t)dy*y;
        if(dot<=0)continue;
        int64_t dot_sq=dot*dot;
        int64_t best_sq=best_dot*best_dot;
        if(!best_dot||dot_sq*best_norm>best_sq*norm||
           (dot_sq*best_norm==best_sq*norm&&dot>best_dot)){
            best_x=x;best_y=y;best_dot=dot;best_norm=norm;
        }
    }
    if(!best_dot){
        if(dx)best_x=dx>0?1:-1;
        else if(dy)best_y=dy>0?1:-1;
    }
    *out_x=best_x;*out_y=best_y;
}
static bool human_path_command(char *command, size_t capacity) {
    if (human_path.phase != HUMAN_PATH_MOVE &&
        human_path.phase != HUMAN_PATH_CORRECT) return false;
    for(;;){
        if(!human_path.point_pending){
            if (human_path.step >= human_path.steps) return false;
            uint16_t next = (uint16_t)(human_path.step + 1u);
            /* The hand-authored point may be farther than one physical HID
             * report. Keep the velocity texture in point timing, but drain
             * each point through continuous <=3 px reports on the Pico side.
             * ARM remains one authored command -> one HID report. */
            uint32_t base = 65536u / human_path.steps;
            uint32_t jpct = 100u;
            if (human_path.phase == HUMAN_PATH_MOVE) {
                jpct = 45u + ((random_next() % 111u) +
                              (random_next() % 111u)) / 2u;
                if (human_path.flick_left) {
                    jpct = 200u + random_next() % 101u;
                    --human_path.flick_left;
                } else if (human_path.flick_chance &&
                           (random_next() % 100u) <
                               human_path.flick_chance) {
                    human_path.flick_left =
                        (uint8_t)(1u + random_next() % 2u);
                    jpct = 200u + random_next() % 101u;
                }
            }
            uint32_t inc = (base * jpct) / 100u;
            if (!inc) inc = 1u;
            if (human_path.leg_distance) {
                uint32_t cap = (uint32_t)(((uint64_t)72u << 16) /
                                          human_path.leg_distance);
                uint32_t floor = base * 2u;
                if (cap < floor) cap = floor;
                if (inc > cap) inc = cap;
            }
            uint32_t progress = human_path.progress_q16 + inc;
            if (next >= human_path.steps || progress >= 65536u) {
                progress = 65536u;
                next = human_path.steps;
            }
            uint32_t t = ease_q16(progress);
            int32_t x=q16_cubic(human_path.leg_x,
                                human_path.control1_x,
                                human_path.control2_x,t);
            int32_t y=q16_cubic(human_path.leg_y,
                                human_path.control1_y,
                                human_path.control2_y,t);
            if (human_path.wander_amp &&
                human_path.phase == HUMAN_PATH_MOVE) {
                uint32_t envelope = progress < 32768u ? progress * 2u :
                                    (65536u - progress) * 2u;
                uint32_t phase = human_path.wander_phase + (uint32_t)(
                    ((uint64_t)progress *
                     human_path.wander_cycles_q8) >> 8);
                uint32_t tri = phase & 65535u;
                tri = tri < 32768u ? tri * 2u :
                                     (65536u - tri) * 2u;
                int32_t centered = (int32_t)tri - 32768;
                int32_t offset = (int32_t)(
                    ((int64_t)human_path.wander_amp * centered *
                     (int32_t)envelope) / 2147483648LL);
                x += (int32_t)(
                    ((int64_t)human_path.norm_x * offset) / 32768);
                y += (int32_t)(
                    ((int64_t)human_path.norm_y * offset) / 32768);
            }
            human_path.pending_x=x;
            human_path.pending_y=y;
            human_path.pending_progress_q16=progress;
            human_path.pending_step=next;
            human_path.point_pending=true;
        }
        int32_t dx=human_path.pending_x-human_path.last_x;
        int32_t dy=human_path.pending_y-human_path.last_y;
        uint64_t distance_sq=(uint64_t)((int64_t)dx*dx)+
                             (uint64_t)((int64_t)dy*dy);
        if(distance_sq>HUMAN_REPORT_MAX_DISTANCE_SQ){
            int32_t report_x,report_y;
            human_cap_report(dx,dy,&report_x,&report_y);
            human_path.last_x+=report_x;
            human_path.last_y+=report_y;
            int n=snprintf(command,capacity,"MMOVE|%ld,%ld,rel,2",
                           (long)report_x,(long)report_y);
            return n>0&&(size_t)n<capacity;
        }
        human_path.last_x=human_path.pending_x;
        human_path.last_y=human_path.pending_y;
        human_path.progress_q16=human_path.pending_progress_q16;
        human_path.step=human_path.pending_step;
        human_path.point_pending=false;
        if(!dx&&!dy&&human_path.step<human_path.steps)continue;
        int n=snprintf(command,capacity,"MMOVE|%ld,%ld,rel,2",
                       (long)dx,(long)dy);
        return n>0&&(size_t)n<capacity;
    }
}
static bool human_path_begin(const uint8_t *payload, uint32_t size,
                             uint8_t path_lane, uint32_t now) {
    human_mix_boot_entropy(now);
    human_side_lock=0;
    HumanPersonalProfile personal=human_personal_profile(payload,size);
    human_turn_p90_deg=personal.enabled?personal.turn_p90_deg:18u;
    HumanBehaviorMode behavior = human_refresh_mode(
        personal.enabled,personal.long_pct);
    ++human_move_serial;
    int32_t x=0, y=0, w=0, h=0;
    int32_t screen_w=clamp_i32(
        json_int_or(payload,size,"screenWidth",HUMAN_SCREEN_DEFAULT_W),640,7680);
    int32_t screen_h=clamp_i32(
        json_int_or(payload,size,"screenHeight",HUMAN_SCREEN_DEFAULT_H),480,4320);
    int32_t margin_pct=clamp_i32(
        json_int_or(payload,size,"softMarginPct",3),1,20);
    if(!human_display_configured) {
        human_virtual_x=screen_w/2;human_virtual_y=screen_h/2;
        human_display_configured=true;
    } else if(screen_w!=human_screen_w||screen_h!=human_screen_h) {
        human_virtual_x=(int32_t)((int64_t)human_virtual_x*screen_w/human_screen_w);
        human_virtual_y=(int32_t)((int64_t)human_virtual_y*screen_h/human_screen_h);
    }
    human_screen_w=screen_w;human_screen_h=screen_h;
    human_soft_boundary=json_int_or(payload,size,"softBoundary",0)==1;
    human_soft_margin_x=human_soft_boundary?
        (screen_w*margin_pct/100>8?screen_w*margin_pct/100:8):0;
    human_soft_margin_y=human_soft_boundary?
        (screen_h*margin_pct/100>8?screen_h*margin_pct/100:8):0;
    human_virtual_x=clamp_i32(human_virtual_x,0,screen_w-1);
    human_virtual_y=clamp_i32(human_virtual_y,0,screen_h-1);
    int32_t relative_mode=json_int_or(payload,size,"relativeMode",0);
    int32_t target_x,target_y;
    uint32_t target_width;
    if(relative_mode==1||relative_mode==2) {
        int32_t radius_min=clamp_i32(
            json_int_or(payload,size,"relativeMin",2),1,700);
        int32_t radius_max=clamp_i32(
            json_int_or(payload,size,"relativeMax",12),1,700);
        if(relative_mode==2) {
            int32_t micro=clamp_i32(
                json_int_or(payload,size,"handMicroPct",45),0,100);
            int32_t medium=clamp_i32(
                json_int_or(payload,size,"handMediumPct",40),0,100);
            int32_t roll=(int32_t)(random_next()%100u);
            if(roll<micro) {
                radius_min=2;radius_max=14;
            } else if(roll<micro+medium) {
                radius_min=20;radius_max=90;
            } else {
                int32_t personal=clamp_i32(
                    json_int_or(payload,size,"handBurstP50Px",300),120,700);
                radius_min=90;radius_max=personal;
            }
        }
        if(radius_max<radius_min){
            int32_t swap=radius_min;radius_min=radius_max;radius_max=swap;
        }
        int32_t rx=0,ry=0;uint32_t radial=0u;
        for(uint8_t attempt=0u;attempt<12u;++attempt){
            rx=(int32_t)random_range_u32(0u,(uint32_t)(radius_max*2))-radius_max;
            ry=(int32_t)random_range_u32(0u,(uint32_t)(radius_max*2))-radius_max;
            radial=isqrt_u32((uint32_t)((int64_t)rx*rx+(int64_t)ry*ry));
            if(radial>=(uint32_t)radius_min&&radial<=(uint32_t)radius_max)break;
        }
        if(radial<(uint32_t)radius_min||radial>(uint32_t)radius_max){
            rx=radius_min;ry=0;
        }
        target_x=soft_steer_axis(human_virtual_x,human_virtual_x+rx,
            screen_w,human_soft_margin_x);
        target_y=soft_steer_axis(human_virtual_y,human_virtual_y+ry,
            screen_h,human_soft_margin_y);
        target_width=(uint32_t)(radius_max-radius_min+1);
    } else {
        if (!json_int(payload,size,"x",&x) || !json_int(payload,size,"y",&y) ||
            !json_int(payload,size,"w",&w) || !json_int(payload,size,"h",&h) ||
            x < 0 || y < 0 || w <= 0 || h <= 0 ||
            x > screen_w - w || y > screen_h - h)
            return false;
        /* Two uniform samples create a center-weighted triangular distribution:
         * ordinary human aim lands away from hard region edges most of the time. */
        target_x=x+(int32_t)random_triangular_u32((uint32_t)w-1u);
        target_y=y+(int32_t)random_triangular_u32((uint32_t)h-1u);
        target_x=soft_steer_axis(human_virtual_x,target_x,
            screen_w,human_soft_margin_x);
        target_y=soft_steer_axis(human_virtual_y,target_y,
            screen_h,human_soft_margin_y);
        target_width=(uint32_t)(w<h?w:h);
    }
    int32_t dx = target_x - human_virtual_x;
    int32_t dy = target_y - human_virtual_y;
    uint32_t distance = isqrt_u32((uint32_t)((int64_t)dx * dx +
                                              (int64_t)dy * dy));
    if (!distance) { dx = 1; target_x++; distance = 1u; }

    int32_t curve_min = clamp_i32(
        json_int_or(payload,size,"curveMinPct",15), 0, 200);
    int32_t curve_max = clamp_i32(
        json_int_or(payload,size,"curveMaxPct",45), 0, 200);
    if (curve_max < curve_min) {
        int32_t swap = curve_min; curve_min = curve_max; curve_max = swap;
    }
    human_leg_curve_min=curve_min;
    human_leg_curve_max=curve_max>189?189:curve_max;
    uint32_t curve_span = (uint32_t)(curve_max - curve_min);
    uint32_t curve_low = 0u, curve_high = curve_span;
    if (behavior == HUMAN_MODE_FOCUSED)
        curve_high = (curve_span * 2u) / 3u;
    else if (behavior == HUMAN_MODE_IDLE)
        curve_low = curve_span / 4u;
    else if (behavior == HUMAN_MODE_FATIGUED)
        curve_low = curve_span / 2u;
    int32_t sampled_curve = curve_min + (int32_t)random_range_u32(
        curve_low, curve_high);
    bool circular_authored=sampled_curve>=190;
    int32_t circular_curve=sampled_curve;
    int32_t curve=(human_last_curve*2+sampled_curve)/3;
    human_last_curve=curve;
    uint32_t hand_signature=0u;uint16_t hand_tempo_ms=0u;
    if(json_hand_signature(payload,size,&hand_signature,&hand_tempo_ms)) {
        /* The recorded hand trace is consumed locally as a stable movement
         * signature. It nudges curve/rhythm without storing or replaying a
         * large point list, keeping the Native actor allocation-free. */
        prng^=hand_signature+(uint32_t)human_moves_since_idle*0x9e3779b9u;
        int32_t signed_bias=(int32_t)(
            (hand_signature^(hand_signature>>16))&15u)-7;
        curve=clamp_i32(curve+signed_bias,curve_min,curve_max);
    }
    if(json_int_or(payload,size,"handProfileV2",0)==1) {
        /* A low displacement/path ratio means the recorded hand reached its
         * target through a wider arc. Preserve that personal geometry without
         * replaying identifiable points or changing the authored destination. */
        int32_t efficiency=clamp_i32(
            json_int_or(payload,size,"handEfficiencyPct",75),5,100);
        int32_t span=curve_max-curve_min;
        int32_t personal_boost=(100-efficiency)*span/200;
        curve=clamp_i32(curve+personal_boost,curve_min,curve_max);
        int32_t turn_bias=((int32_t)personal.turn_p50_deg-8)/2;
        curve=clamp_i32(curve+turn_bias,curve_min,curve_max);
    }
    int32_t move_min = clamp_i32(
        json_int_or(payload,size,"moveTimeMin",0), 0, 30000);
    int32_t move_max = clamp_i32(
        json_int_or(payload,size,"moveTimeMax",0), 0, 30000);
    if (move_max < move_min) {
        int32_t swap = move_min; move_min = move_max; move_max = swap;
    }
    uint8_t speed_control=(uint8_t)clamp_i32(json_int_or(payload,size,"speedControl",0),0,6);
    uint8_t selected_speed_mode=speed_control;
    uint32_t speed_target=0u,speed_cap=0u;
    if(speed_control) {
        uint32_t maximum=(uint32_t)clamp_i32(json_int_or(payload,size,"handSpeedMax",1600),150,3000);
        speed_cap=(uint32_t)clamp_i32(json_int_or(payload,size,"speedCap",(int32_t)maximum),150,(int32_t)maximum);
        uint32_t minimum=(uint32_t)clamp_i32(json_int_or(payload,size,"handSpeedMin",700),150,(int32_t)speed_cap);
        if(speed_control==5u) {
            uint32_t slow=(uint32_t)clamp_i32(json_int_or(payload,size,"speedSlowWeight",20),0,100);
            uint32_t normal=(uint32_t)clamp_i32(json_int_or(payload,size,"speedNormalWeight",50),0,100);
            uint32_t fast=(uint32_t)clamp_i32(json_int_or(payload,size,"speedFastWeight",30),0,100);
            uint32_t duration=(uint32_t)clamp_i32(json_int_or(payload,size,"fatigueDurationMs",0),0,86400000);
            if (duration) {
                uint32_t age=game_elapsed_ms<duration?game_elapsed_ms:duration;
                uint32_t end_slow=(uint32_t)clamp_i32(json_int_or(payload,size,"fatigueSlowEnd",(int32_t)slow),0,100);
                uint32_t end_fast=(uint32_t)clamp_i32(json_int_or(payload,size,"fatigueFastEnd",(int32_t)fast),0,100);
                slow=(uint32_t)((int64_t)slow+((int64_t)end_slow-slow)*age/duration);
                fast=(uint32_t)((int64_t)fast+((int64_t)end_fast-fast)*age/duration);
                if(slow+fast>100u)return false;
                normal=100u-slow-fast;
            }
            if(!slow&&!normal&&!fast)return false;
            uint32_t pick=random_next()%(slow+normal+fast);
            selected_speed_mode=pick<slow?2u:pick<slow+normal?3u:4u;
        }
        uint32_t low=minimum,high=speed_cap;
        if(selected_speed_mode==2u){low=150u;high=(minimum+speed_cap)/2u;}
        else if(selected_speed_mode==3u)high=minimum+(speed_cap-minimum)*2u/3u;
        else if(selected_speed_mode==4u){low=speed_cap*85u/100u;if(low<minimum)low=minimum;}
        else if(selected_speed_mode==6u){
            low=(uint32_t)clamp_i32(json_int_or(payload,size,"speedCustomMin",300),150,(int32_t)speed_cap);
            high=(uint32_t)clamp_i32(json_int_or(payload,size,"speedCustomMax",530),(int32_t)low,(int32_t)speed_cap);
        }
        speed_target=random_range_u32(low,high);
    }
    uint32_t duration;
    if(speed_control) duration=distance*1000u/speed_target;
    else if (move_max > 0) duration = human_mode_sample(
        (uint32_t)(move_min > 0 ? move_min : 1),
        (uint32_t)move_max, behavior);
    else {
        int32_t profile_speed_min=clamp_i32(
            json_int_or(payload,size,"handSpeedMin",700),150,3000);
        int32_t profile_speed_max=clamp_i32(
            json_int_or(payload,size,"handSpeedMax",1600),150,3000);
        if(profile_speed_max<profile_speed_min){
            int32_t swap=profile_speed_min;profile_speed_min=profile_speed_max;
            profile_speed_max=swap;
        }
        uint32_t speed_low=(uint32_t)profile_speed_min;
        uint32_t speed_high=(uint32_t)profile_speed_max;
        uint32_t speed_span=speed_high-speed_low;
        if(behavior==HUMAN_MODE_FOCUSED)speed_low+=speed_span/3u;
        else if(behavior==HUMAN_MODE_IDLE)speed_high-=speed_span/5u;
        else if(behavior==HUMAN_MODE_FATIGUED)speed_high-=speed_span/3u;
        uint32_t sampled_speed = random_range_u32(speed_low,speed_high);
        uint32_t speed = (human_last_speed * 2u + sampled_speed) / 3u;
        human_last_speed=speed;
        duration = distance * 1000u / speed;
        /* Integer Fitts-style cost: small/far targets take longer to acquire,
         * while large nearby regions stay fluid. */
        if(target_width<12u)target_width=12u;
        uint32_t difficulty=integer_log2_u32(
            1u+(distance*64u)/target_width);
        duration+=difficulty*42u;
    }
    duration = (uint32_t)clamp_i32((int32_t)duration, 120, 3000);
    uint16_t steps = (uint16_t)clamp_i32(
        (int32_t)((distance + 5u) / 6u),
        HUMAN_PATH_MIN_STEPS, HUMAN_PATH_MAX_STEPS);

    memset(&human_path, 0, sizeof(human_path));
    human_path.speed_target=(uint16_t)speed_target;
    human_path.speed_cap=(uint16_t)speed_cap;
    human_path.speed_mode=selected_speed_mode;
    human_path.profile_source=(uint8_t)clamp_i32(json_int_or(payload,size,"handProfileSourceId",0),0,1);
    human_path.speed_started=human_path.speed_last_sent=now;
    human_path.phase = HUMAN_PATH_BEFORE;
    human_path.lane = path_lane;
    human_path.start_x = human_virtual_x;
    human_path.start_y = human_virtual_y;
    human_path.target_x = target_x;
    human_path.target_y = target_y;
    human_path.step_delay_ms = (uint16_t)clamp_i32(
        (int32_t)(duration / steps), 2, 40);
    if(hand_tempo_ms)
        human_path.step_delay_ms=(uint16_t)clamp_i32(
            (human_path.step_delay_ms*3+hand_tempo_ms)/4,2,40);
    /* v3.3: bursts belong to deliberate motion, not to 2 px twitches. */
    human_path.flick_chance=distance>=60u?8u:0u;
    /* v3.3: most moves carry a light tremor; some wander visibly.  Both stay
     * far below the authored curve bands and vanish at the endpoints. */
    if(distance>=80u) {
        uint32_t wander_pct=(random_next()%100u)<85u?
            random_range_u32(15u,35u):random_range_u32(40u,80u);
        human_path.wander_amp=(uint16_t)clamp_i32(
            (int32_t)(distance*wander_pct/1000u),1,40);
        human_path.wander_cycles_q8=(uint16_t)(
            random_range_u32(1u,3u)<<8);
        human_path.wander_phase=random_next();
    } else human_path.wander_amp=0u;
    human_leg_continue=false;
    int32_t before_min = clamp_i32(
        json_int_or(payload,size,"pauseBeforeMin",120), 0, 30000);
    int32_t before_max = clamp_i32(
        json_int_or(payload,size,"pauseBeforeMax",450), 0, 30000);
    if (before_max < before_min) {
        int32_t swap=before_min; before_min=before_max; before_max=swap;
    }
    int32_t after_min = clamp_i32(
        json_int_or(payload,size,"pauseAfterMin",150), 0, 30000);
    int32_t after_max = clamp_i32(
        json_int_or(payload,size,"pauseAfterMax",600), 0, 30000);
    if (after_max < after_min) {
        int32_t swap=after_min; after_min=after_max; after_max=swap;
    }
    human_path.next_due = now + human_personal_pause(
        (uint32_t)before_min,(uint32_t)before_max,behavior,&personal);
    /* v3.3: a hand that rested needs a beat to re-engage; the opening steps
     * of the first move after a long idle run slower instead of snapping to
     * full cruise speed. */
    if(human_last_move_end) {
        uint32_t idle_gap=now-human_last_move_end;
        if((int32_t)idle_gap>=0&&idle_gap>=2200u) {
            human_path.next_due+=(uint32_t)clamp_i32(
                (int32_t)(idle_gap/32u),80,350);
            human_path.warmup_steps=(uint16_t)(steps/6u?steps/6u:1u);
        }
    }
    human_path.speed_before=human_path.next_due-now;
    human_path.after_ms = (uint16_t)human_personal_pause(
        (uint32_t)after_min,(uint32_t)after_max,behavior,&personal);
    human_path.speed_after=human_path.after_ms;
    int32_t idle_every_min=clamp_i32(
        json_int_or(payload,size,"idleEveryMin",5),1,1000);
    int32_t idle_every_max=clamp_i32(
        json_int_or(payload,size,"idleEveryMax",12),1,1000);
    if(idle_every_max<idle_every_min){
        int32_t swap=idle_every_min;idle_every_min=idle_every_max;
        idle_every_max=swap;
    }
    if(!human_next_idle)human_next_idle=(uint16_t)random_range_u32(
        (uint32_t)idle_every_min,(uint32_t)idle_every_max);
    if(++human_moves_since_idle>=human_next_idle){
        int32_t idle_min=clamp_i32(
            json_int_or(payload,size,"idlePauseMin",800),0,30000);
        int32_t idle_max=clamp_i32(
            json_int_or(payload,size,"idlePauseMax",3000),0,30000);
        if(idle_max<idle_min){int32_t swap=idle_min;idle_min=idle_max;idle_max=swap;}
        uint32_t total=(uint32_t)human_path.after_ms+
            random_range_u32((uint32_t)idle_min,(uint32_t)idle_max);
        human_path.after_ms=(uint16_t)(total>60000u?60000u:total);
        human_path.speed_idle=human_path.after_ms-human_path.speed_after;
        human_moves_since_idle=0u;
        human_next_idle=(uint16_t)random_range_u32(
            (uint32_t)idle_every_min,(uint32_t)idle_every_max);
    }

    int32_t mid_chance=clamp_i32(
        json_int_or(payload,size,"midPauseChance",12),0,100);
    if ((int32_t)(random_next()%100u) < mid_chance) {
        int32_t mid_min=clamp_i32(
            json_int_or(payload,size,"midPauseMin",100),0,30000);
        int32_t mid_max=clamp_i32(
            json_int_or(payload,size,"midPauseMax",500),0,30000);
        if(mid_max<mid_min){int32_t swap=mid_min;mid_min=mid_max;mid_max=swap;}
        human_path.mid_pause_ms=(uint16_t)human_personal_pause(
            (uint32_t)mid_min,(uint32_t)mid_max,behavior,&personal);
        human_path.mid_pause_step=(uint16_t)random_range_u32(
            steps/3u,(steps*2u)/3u);
    }
    int32_t over_chance=clamp_i32(
        json_int_or(payload,size,"overshootChance",15),0,100);
    if(json_int_or(payload,size,"handProfileV2",0)==1) {
        int32_t personal_correction=clamp_i32(
            json_int_or(payload,size,"handCorrectionPct",0),0,100);
        if(personal_correction>over_chance)
            over_chance=personal_correction;
    }
    if(behavior==HUMAN_MODE_FOCUSED)over_chance=over_chance*3/4;
    else if(behavior==HUMAN_MODE_IDLE)over_chance+=5;
    else if(behavior==HUMAN_MODE_FATIGUED)over_chance+=10;
    over_chance=clamp_i32(over_chance,0,100);
    if(circular_authored)over_chance=0; /* circular geometry owns the endpoint */
    if(distance>=80u&&(int32_t)(random_next()%100u)<over_chance) {
        uint32_t extra=random_range_u32(3u,20u);
        human_path.target_x=target_x;
        human_path.target_y=target_y;
        human_path.correction_steps=(uint16_t)clamp_i32(
            (int32_t)(extra/2u),4,12);
        dx += (int32_t)((int64_t)dx*extra/distance);
        dy += (int32_t)((int64_t)dy*extra/distance);
    }
    if(human_soft_boundary) {
        dx=clamp_i32(human_virtual_x+dx,human_soft_margin_x,
            screen_w-1-human_soft_margin_x)-human_virtual_x;
        dy=clamp_i32(human_virtual_y+dy,human_soft_margin_y,
            screen_h-1-human_soft_margin_y)-human_virtual_y;
    }
    /* 190..200 is an explicitly authored circular range. Build one coherent
     * half-ellipse from two locked-side legs instead of forcing every curved
     * move through the same exaggerated quadratic bow. */
    if(circular_authored&&distance>=120u) {
        int32_t low_x=human_soft_boundary?human_soft_margin_x:0;
        int32_t high_x=human_soft_boundary?
            screen_w-1-human_soft_margin_x:screen_w-1;
        int32_t low_y=human_soft_boundary?human_soft_margin_y:0;
        int32_t high_y=human_soft_boundary?
            screen_h-1-human_soft_margin_y:screen_h-1;
        int32_t base_x=human_virtual_x+dx/2;
        int32_t base_y=human_virtual_y+dy/2;
        uint32_t radius_pct=30u+(uint32_t)(circular_curve-190)*2u;
        int32_t radius=(int32_t)(distance*radius_pct/100u);
        int32_t off_x=(int32_t)(-(int64_t)dy*radius/distance);
        int32_t off_y=(int32_t)((int64_t)dx*radius/distance);
        int32_t preferred=(random_next()%100u)<68u?human_last_side:
            -human_last_side;
        int32_t px=clamp_i32(base_x+off_x*preferred,low_x,high_x);
        int32_t py=clamp_i32(base_y+off_y*preferred,low_y,high_y);
        int32_t ax=clamp_i32(base_x-off_x*preferred,low_x,high_x);
        int32_t ay=clamp_i32(base_y-off_y*preferred,low_y,high_y);
        uint32_t preferred_room=isqrt_u32((uint32_t)(
            (int64_t)(px-base_x)*(px-base_x)+
            (int64_t)(py-base_y)*(py-base_y)));
        uint32_t alternate_room=isqrt_u32((uint32_t)(
            (int64_t)(ax-base_x)*(ax-base_x)+
            (int64_t)(ay-base_y)*(ay-base_y)));
        if(alternate_room>preferred_room+2u) {
            px=ax;py=ay;preferred=-preferred;
        }
        human_side_lock=(int8_t)preferred;
        human_last_side=preferred;
        int32_t waypoint_x=px-human_virtual_x;
        int32_t waypoint_y=py-human_virtual_y;
        human_path.second_leg_x=dx-waypoint_x;
        human_path.second_leg_y=dy-waypoint_y;
        human_path.second_leg_steps=(uint16_t)clamp_i32(
            (int32_t)(steps/2u),8,HUMAN_PATH_MAX_STEPS);
        int32_t leg_curve=130+(circular_curve-190)*3;
        human_leg_curve_min=clamp_i32(leg_curve-6,0,200);
        human_leg_curve_max=clamp_i32(leg_curve+6,0,200);
        human_path.second_leg_curve=leg_curve;
        human_path.second_leg_pending=true;
        human_leg(waypoint_x,waypoint_y,(uint16_t)clamp_i32(
            (int32_t)(steps-steps/2u),8,HUMAN_PATH_MAX_STEPS),leg_curve);
    } else {
        /* Ordinary multi-leg motion is deliberately rare and shallow. LongPct
         * classifies the recorded trace; it is not a circular-path chance. */
        uint32_t multi_chance=behavior==HUMAN_MODE_FOCUSED?10u:
            behavior==HUMAN_MODE_NORMAL?18u:
            behavior==HUMAN_MODE_IDLE?25u:32u;
        if(distance>=600u&&(random_next()%100u)<multi_chance) {
        uint32_t first_pct=random_range_u32(52u,72u);
        int32_t waypoint_x=(int32_t)((int64_t)dx*first_pct/100u);
        int32_t waypoint_y=(int32_t)((int64_t)dy*first_pct/100u);
        int32_t bend;
        if(personal.enabled) {
            uint32_t turn=random_range_u32(
                personal.turn_p50_deg,personal.turn_p90_deg);
            uint32_t personal_bend=distance*turn/450u;
            bend=(int32_t)clamp_i32((int32_t)personal_bend,
                (int32_t)(distance/100u+1u),(int32_t)(distance/25u+1u));
        } else bend=(int32_t)random_range_u32(
            distance/100u+1u,distance/25u+1u);
        if(random_next()&1u)bend=-bend;
        waypoint_x+=(int32_t)(-(int64_t)dy*bend/(distance?distance:1u));
        waypoint_y+=(int32_t)((int64_t)dx*bend/(distance?distance:1u));
        int32_t waypoint_global_x=clamp_i32(
            human_virtual_x+waypoint_x,0,screen_w-1);
        int32_t waypoint_global_y=clamp_i32(
            human_virtual_y+waypoint_y,0,screen_h-1);
        waypoint_x=waypoint_global_x-human_virtual_x;
        waypoint_y=waypoint_global_y-human_virtual_y;
        human_path.second_leg_x=dx-waypoint_x;
        human_path.second_leg_y=dy-waypoint_y;
        human_path.second_leg_steps=(uint16_t)clamp_i32(
            (int32_t)(steps-(steps*first_pct)/100u),8,HUMAN_PATH_MAX_STEPS);
        uint32_t curve_delta_max=8u;
        if(personal.enabled)curve_delta_max=(uint32_t)clamp_i32(
            4+((int32_t)personal.turn_p90_deg-
               (int32_t)personal.turn_p50_deg)/4,4,8);
        int32_t curve_delta=(int32_t)random_range_u32(2u,curve_delta_max);
        if(random_next()&1u)curve_delta=-curve_delta;
        human_path.second_leg_curve=clamp_i32(curve+curve_delta,0,200);
        human_path.second_leg_pending=true;
        uint16_t first_steps=(uint16_t)clamp_i32(
            (int32_t)((steps*first_pct)/100u),8,HUMAN_PATH_MAX_STEPS);
        human_leg(waypoint_x,waypoint_y,first_steps,curve);
        } else human_leg(dx,dy,steps,curve);
    }
    if(human_path.mid_pause_ms)
        human_path.mid_pause_step=(uint16_t)random_range_u32(
            human_path.steps/3u,(human_path.steps*2u)/3u);
    return true;
}
static bool queue_frame(const char *payload, uint32_t now, ArmState next, bool fresh) {
    uint8_t sum = 0;
    if (fresh) {
        size_t length = strlen(payload);
        if (length >= sizeof(pending_payload)) return false;
        memcpy(pending_payload, payload, length + 1u);
        retry_count = 0u;
    }
    for (const char *p = payload; *p; ++p) sum = (uint8_t)(sum + (uint8_t)*p);
    int n = snprintf(tx, sizeof(tx), "#%02X|%s\n", sum, payload);
    if (n <= 0 || (size_t)n >= sizeof(tx)) return false;
    tx_len = (uint8_t)n; tx_pos = 0;
    deadline = now + ARM_ACK_TIMEOUT_MS; state = next; return true;
}
static bool queue_payload(const char *payload, uint32_t now, ArmState next) {
    return queue_frame(payload, now, next, true);
}
static bool retry_pending(uint32_t now) {
    if (!pending_payload[0] || retry_count >= ARM_RETRY_MAX) return false;
    ++retry_count;
    return queue_frame(pending_payload, now, state, false);
}
static void set_fault(const char *text) {
    snprintf(fault_text, sizeof(fault_text), "%s", text ? text : "unknown");
    state = ARM_FAULT; tx_len = tx_pos = rx_len = 0;
    sound_pending = sound_active = false;
}
static void set_reply_fault(const char *line) {
    snprintf(fault_text, sizeof(fault_text), "reply=%.*s", (int)(sizeof(fault_text) - 7u), line);
    state = ARM_FAULT; tx_len = tx_pos = rx_len = 0;
    sound_pending = sound_active = false;
}
static bool queue_sound(uint32_t now) {
    if (reached(now, sound_deadline)) {
        sound_pending = false; sound_event_pending = true;
        sound_event_detected = false; sound_peak = 0; return true;
    }
    uint32_t timeout = sound_deadline - now;
    char command[48];
    int n = snprintf(command, sizeof(command), "ASND|%u,%u,%lu",
                     sound_threshold, sound_minimum, (unsigned long)timeout);
    if (n <= 0 || (size_t)n >= sizeof(command) ||
        !queue_payload(command, now, ARM_SOUND_ARM)) return false;
    sound_pending = false; return true;
}
void arm_uart_mouse_init(void) {
    uart_init(ARM_UART, ARM_UART_BAUD);
    gpio_set_function(ARM_UART_TX_PIN, GPIO_FUNC_UART);
    gpio_set_function(ARM_UART_RX_PIN, GPIO_FUNC_UART);
    uart_set_format(ARM_UART, 8, 1, UART_PARITY_NONE);
    uart_set_fifo_enabled(ARM_UART, true); state = ARM_IDLE;
    arm_ready = false; fault_text[0] = 0; pending_payload[0] = 0;
    live_reply_pending=false;live_reply[0]=0;
    sound_result_latched=false; halt_supersedes_move=false;
    host_usb_seen=false;host_usb_state=ARM_HOST_USB_UNKNOWN;
    memset(&human_path,0,sizeof(human_path));
    human_screen_w=HUMAN_SCREEN_DEFAULT_W;
    human_screen_h=HUMAN_SCREEN_DEFAULT_H;
    human_virtual_x=human_screen_w/2;human_virtual_y=human_screen_h/2;
    human_display_configured=false;human_soft_boundary=false;
    human_soft_margin_x=human_soft_margin_y=0;
    human_moves_since_idle=human_next_idle=0u;
    human_last_speed=1050u;human_last_curve=30;human_last_side=1;
    human_mode=HUMAN_MODE_NORMAL;human_mode_moves_left=0u;
    human_move_serial=0u;human_boot_mixed=false;human_turn_p90_deg=18u;
    human_side_lock=0;human_leg_curve_min=human_leg_curve_max=0;
    human_exit_x=human_exit_y=0;human_leg_continue=false;
    human_last_move_end=0u;
    (void)smooth_q16;
    prng=0x6d2b79f5u;
}
bool arm_uart_mouse_probe(uint32_t now) {
    if (state != ARM_IDLE) return false;
    while (uart_is_readable(ARM_UART)) (void)uart_getc(ARM_UART);
    rx_len = 0u;
    return queue_payload("HVER", now, ARM_PROBE);
}
ArmMouseSubmit arm_uart_mouse_submit(const AbvmVm *vm, const AbvmEvent *event, uint32_t now) {
    if (!event || event->opcode != ABVM_OP_RMOUSE) return ARM_MOUSE_UNSUPPORTED;
    /* One mouse command may wait behind the in-flight UART frame.  This is
     * required when the parallel sound lane is still arming ASND while the
     * motion lane advances.  Keep the queue bounded to one command and never
     * admit work during probe, calibration, halt, or fault handling. */
    if (!arm_ready || state == ARM_FAULT || state == ARM_HALT ||
        state == ARM_PROBE || state == ARM_SOUND_CAL || completion_pending ||
        deferred_mouse_pending || halt_pending)
        return ARM_MOUSE_BUSY;
    const uint8_t *payload; uint32_t size;
    if (!abvm_constant(vm,event->operand_a,ABVM_CONST_MOUSE,&payload,&size)) return ARM_MOUSE_INVALID;
    if(human_path.phase!=HUMAN_PATH_IDLE)return ARM_MOUSE_BUSY;
    if(!human_path_begin(payload,size,event->lane,now))return ARM_MOUSE_INVALID;
    return ARM_MOUSE_ACCEPTED;
}
bool arm_uart_mouse_ambient_config(const AbvmVm *vm,uint16_t *constant_id,
    uint8_t *environment_mask,uint32_t *interval_min_ms,
    uint32_t *interval_max_ms) {
    const uint8_t *payload;uint32_t size;uint16_t id;
    if(!vm||!constant_id||!environment_mask||!interval_min_ms||
       !interval_max_ms||
       !abvm_find_constant(vm,ABVM_CONST_MOUSE,&id,&payload,&size)||
       json_int_or(payload,size,"ambientProfile",0)!=1)
        return false;
    int32_t mask=clamp_i32(
        json_int_or(payload,size,"ambientEnvironmentMask",0),0,255);
    int32_t low=clamp_i32(
        json_int_or(payload,size,"ambientIntervalMinMs",500),250,10000);
    int32_t high=clamp_i32(
        json_int_or(payload,size,"ambientIntervalMaxMs",1800),250,10000);
    if(!mask)return false;
    if(high<low){int32_t swap=low;low=high;high=swap;}
    *constant_id=id;*environment_mask=(uint8_t)mask;
    *interval_min_ms=(uint32_t)low;*interval_max_ms=(uint32_t)high;
    return true;
}
ArmMouseSubmit arm_uart_mouse_submit_ambient(const AbvmVm *vm,
    uint16_t constant_id,uint32_t now) {
    if(!vm||!arm_ready||state==ARM_FAULT||state==ARM_HALT||
       state==ARM_PROBE||state==ARM_SOUND_CAL||completion_pending||
       deferred_mouse_pending||halt_pending||
       human_path.phase!=HUMAN_PATH_IDLE||state!=ARM_IDLE)
        return ARM_MOUSE_BUSY;
    const uint8_t *payload;uint32_t size;
    if(!abvm_constant(vm,constant_id,ABVM_CONST_MOUSE,&payload,&size)||
       json_int_or(payload,size,"ambientProfile",0)!=1)
        return ARM_MOUSE_INVALID;
    return human_path_begin(payload,size,ARM_INTERNAL_LANE,now)?
        ARM_MOUSE_ACCEPTED:ARM_MOUSE_INVALID;
}
bool arm_uart_mouse_internal_completion(uint8_t completed_lane) {
    return completed_lane==ARM_INTERNAL_LANE;
}
static ArmMouseSubmit submit_direct(const char *command, uint32_t now,
                                    uint8_t direct_lane) {
    if (!command ||
        (strncmp(command, "MMOVE|", 6u) &&
         strncmp(command, "MCLICK|", 7u) &&
         strncmp(command, "MWHEEL|", 7u) &&
         strncmp(command, "MDOWN|", 6u) &&
         strncmp(command, "MUP|", 4u) &&
         strncmp(command, "KCOMBO|", 7u) &&
         strncmp(command, "KDOWN|", 6u) &&
         strncmp(command, "KUP|", 4u) &&
         strncmp(command, "KTEXT|", 6u)) ||
        strlen(command) >= sizeof(deferred_mouse))
        return ARM_MOUSE_INVALID;
    /* ARM 2.8 latches a detected ASND result and ACKs later MMOVEs without
     * moving until ASNDCANCEL/rearm.  Classroom live preview must be
     * independent of that completed runtime watch.  Cancel only the latched
     * result, then run the command through the existing bounded defer slot. */
    if (direct_lane == ARM_LIVE_LANE && sound_result_latched) {
        if (!arm_ready || completion_pending || state != ARM_IDLE ||
            deferred_mouse_pending || halt_pending)
            return ARM_MOUSE_BUSY;
        memcpy(deferred_mouse, command, strlen(command) + 1u);
        deferred_lane=direct_lane;deferred_mouse_pending=true;
        sound_result_latched=false;
        if (!queue_payload("ASNDCANCEL",now,ARM_SOUND_CANCEL)) {
            deferred_mouse_pending=false;
            return ARM_MOUSE_INVALID;
        }
        return ARM_MOUSE_ACCEPTED;
    }
    if (!arm_ready || state == ARM_FAULT || state == ARM_HALT ||
        state == ARM_PROBE || state == ARM_SOUND_CAL ||
        completion_pending || halt_pending)
        return ARM_MOUSE_BUSY;
    if (state == ARM_IDLE) {
        if (!queue_payload(command, now, ARM_MOVE)) return ARM_MOUSE_INVALID;
        lane = direct_lane;
        return ARM_MOUSE_ACCEPTED;
    }
    if (state != ARM_MOVE) return ARM_MOUSE_BUSY;
    /* Classroom Studio streams absolute path points faster than the arm's
     * acknowledgement cadence. Keep one bounded pending point and coalesce it
     * to the newest target instead of overflowing UART or blocking USB CDC. */
    memcpy(deferred_mouse, command, strlen(command) + 1u);
    deferred_lane = direct_lane;
    deferred_mouse_pending = true;
    return ARM_MOUSE_ACCEPTED;
}
ArmMouseSubmit arm_uart_mouse_submit_live(const char *command, uint32_t now) {
    return submit_direct(command,now,ARM_LIVE_LANE);
}
ArmMouseSubmit arm_uart_mouse_submit_internal(const char *command, uint32_t now) {
    return submit_direct(command,now,ARM_INTERNAL_LANE);
}
bool arm_uart_mouse_take_live_reply(char *reply, size_t capacity) {
    if (!live_reply_pending || !reply || capacity == 0u) return false;
    snprintf(reply, capacity, "%s", live_reply);
    live_reply_pending=false;live_reply[0]=0;
    return true;
}
ArmSoundSubmit arm_uart_sound_arm(const AbvmVm *vm, const AbvmEvent *event, uint32_t now) {
    if (!event || event->type != ABVM_EVENT_WATCH_ARMED || event->flags != 2u)
        return ARM_SOUND_UNSUPPORTED;
    if (!arm_ready || state==ARM_FAULT||state==ARM_HALT||sound_pending||sound_active) return ARM_SOUND_BUSY;
    const uint8_t *payload; uint32_t size;
    if (!abvm_constant(vm,event->constant_id,ABVM_CONST_SOUND,&payload,&size)||
        (size!=8u&&size!=12u))
        return ARM_SOUND_INVALID;
    sound_profile=read_u16_le(payload); sound_threshold=read_u16_le(payload+2u);
    sound_result_latched=false;
    sound_minimum=(uint16_t)read_u32_le(payload+4u);
    sound_uses_calibration=false;
    if (!sound_threshold) {
        if (!calibration_store_sound_get(sound_profile,&sound_threshold,&sound_minimum))
            return ARM_SOUND_INVALID;
        sound_uses_calibration=true;
    }
    if (!sound_profile||!sound_threshold||sound_threshold>1023u||!sound_minimum)
        return ARM_SOUND_INVALID;
    sound_deadline=now+(event->operand_b?event->operand_b:1u);
    sound_pending=true;
    if (state==ARM_IDLE&&!queue_sound(now)) return ARM_SOUND_INVALID;
    return ARM_SOUND_ACCEPTED;
}
bool arm_uart_sound_test_start(uint32_t now,uint16_t threshold,
                               uint16_t minimum_ms,uint32_t timeout_ms) {
    if (!arm_ready || state==ARM_FAULT || state==ARM_HALT ||
        state==ARM_PROBE || state==ARM_SOUND_CAL || sound_pending ||
        sound_active || !threshold || threshold>1023u || !minimum_ms ||
        !timeout_ms) return false;
    sound_profile=0u;sound_threshold=threshold;sound_minimum=minimum_ms;
    sound_result_latched=false;
    sound_uses_calibration=false;sound_deadline=now+timeout_ms;
    sound_pending=true;
    if (state==ARM_IDLE&&!queue_sound(now)) {
        sound_pending=false; return false;
    }
    return true;
}
bool arm_uart_sound_restart(uint32_t now,uint16_t profile,
                            uint16_t threshold,uint16_t minimum_ms,
                            uint32_t timeout_ms) {
    if (!arm_ready || state!=ARM_IDLE || sound_pending || sound_active ||
        deferred_mouse_pending || halt_pending || !profile || !minimum_ms ||
        !timeout_ms) return false;
    sound_uses_calibration=false;
    if (!threshold) {
        if (!calibration_store_sound_get(profile,&threshold,&minimum_ms))
            return false;
        sound_uses_calibration=true;
    }
    if (!threshold || threshold>1023u) return false;
    sound_profile=profile;sound_threshold=threshold;sound_minimum=minimum_ms;
    sound_result_latched=false;
    sound_deadline=now+timeout_ms;sound_pending=true;
    if (!queue_sound(now)) {
        sound_pending=false; return false;
    }
    return true;
}
uint16_t arm_uart_sound_threshold(void){return sound_threshold;}
uint16_t arm_uart_sound_minimum(void){return sound_minimum;}
bool arm_uart_sound_uses_calibration(void){return sound_uses_calibration;}
bool arm_uart_sound_calibration_start(uint32_t now, uint16_t duration_ms) {
    if (!arm_ready || state!=ARM_IDLE || sound_pending || sound_active ||
        deferred_mouse_pending || halt_pending || duration_ms<10u || duration_ms>1000u) return false;
    char command[24]; int n=snprintf(command,sizeof(command),"SCAL|%u",duration_ms);
    return n>0&&(size_t)n<sizeof(command)&&queue_payload(command,now+duration_ms,ARM_SOUND_CAL);
}
bool arm_uart_sound_calibration_take(uint16_t *average,uint16_t *peak) {
    if(!calibration_result_pending||!average||!peak)return false;
    *average=calibration_average;*peak=calibration_peak;calibration_result_pending=false;return true;
}
static uint16_t parse_value(const char *line,const char *key) {
    const char *p=strstr(line,key);if(!p)return 0u;unsigned long v=strtoul(p+strlen(key),NULL,10);return v>65535u?65535u:(uint16_t)v;
}
static uint16_t parse_peak(const char *line) {
    const char *p=strstr(line,"|peak=");
    if (!p) return 0;
    unsigned long value=strtoul(p+6,NULL,10);
    return value>65535u?65535u:(uint16_t)value;
}
static bool queue_deferred_mouse(uint32_t now) {
    if (!deferred_mouse_pending) return true;
    if (!queue_payload(deferred_mouse,now,ARM_MOVE)) return false;
    lane=deferred_lane; deferred_mouse_pending=false; return true;
}
static void handle_line(uint32_t now) {
    rx[rx_len]=0;
    if (!strcmp(rx,"EVT|HOSTUSB|DOWN")) {
        host_usb_seen=true;host_usb_state=ARM_HOST_USB_DOWN;return;
    }
    if (!strcmp(rx,"EVT|HOSTUSB|SUSPEND")) {
        host_usb_seen=true;host_usb_state=ARM_HOST_USB_SUSPEND;return;
    }
    if (!strcmp(rx,"EVT|HOSTUSB|UP")) {
        host_usb_seen=true;host_usb_state=ARM_HOST_USB_UP;return;
    }
    if (!strncmp(rx,"EVT|ASND|DETECTED",17)) {
        sound_peak=parse_peak(rx); sound_event_detected=true;
        sound_event_pending=true; sound_active=false;
        sound_result_latched=true; return;
    }
    if (!strncmp(rx,"EVT|ASND|TIMEOUT",16)) {
        sound_peak=parse_peak(rx); sound_event_detected=false;
        sound_event_pending=true; sound_active=false;
        sound_result_latched=false; return;
    }
    if (!strncmp(rx,"EVT|",4)) return;
    /* During stop, a prior motion reply must not complete or retry motion.
     * Once HALT is queued, only OK|HALT acknowledges that transaction. */
    if (halt_supersedes_move && state==ARM_MOVE && halt_pending) return;
    /* A stale HALT reply cannot confirm a frame still in our TX buffer. */
    if (halt_supersedes_move && state==ARM_HALT && tx_len &&
        !strcmp(rx,"OK|HALT")) return;
    if (halt_supersedes_move && state==ARM_HALT &&
        ((!strncmp(rx,"OK|",3) && strcmp(rx,"OK|HALT")) ||
         !strncmp(rx,"ERR|ABORTED|",12))) return;
    if (state==ARM_PROBE&&!strncmp(rx,"OK|HVER|",8)) {
        const char *value=rx+8; const char *separator=strchr(value,'|');
        size_t length=separator?(size_t)(separator-value):strlen(value);
        if (length>=sizeof(arm_version)) length=sizeof(arm_version)-1u;
        memcpy(arm_version,value,length); arm_version[length]=0;
        if (!strstr(rx,"|REL=1")||!strstr(rx,"|ASND=1")) {
            set_reply_fault("ERR|INCOMPATIBLE|HVER"); return;
        }
        arm_ready=true; pending_payload[0]=0; state=ARM_IDLE; return;
    }
    if (state==ARM_SOUND_CAL&&!strncmp(rx,"OK|SCAL|",8)) {
        calibration_average=parse_value(rx,"|avg=");calibration_peak=parse_value(rx,"|max=");
        calibration_result_pending=true;pending_payload[0]=0;state=ARM_IDLE;return;
    }
    if (state==ARM_MOVE&&!strncmp(rx,"OK|",3)) {
        if (lane == ARM_LIVE_LANE || lane == ARM_INTERNAL_LANE) {
            /* Dense MMOVE is write-only at the PC bridge. Other live actions
             * wait for the arm acknowledgement and receive it through CDC. */
            if (lane==ARM_LIVE_LANE&&strncmp(pending_payload,"MMOVE|",6u)) {
                snprintf(live_reply,sizeof(live_reply),"%s",rx);
                live_reply_pending=true;
            }
        } else if (!strcmp(rx,"OK|MMOVE")&&
                   human_path.phase!=HUMAN_PATH_IDLE&&
                   lane==human_path.lane) {
            pending_payload[0]=0;state=ARM_IDLE;
            if(human_path.step>=human_path.steps) {
                if(human_path.phase==HUMAN_PATH_MOVE&&
                   human_path.second_leg_pending) {
                    int32_t next_x=human_path.second_leg_x;
                    int32_t next_y=human_path.second_leg_y;
                    int32_t next_curve=human_path.second_leg_curve;
                    uint16_t next_steps=human_path.second_leg_steps;
                    human_virtual_x+=human_path.leg_x;
                    human_virtual_y+=human_path.leg_y;
                    human_path.start_x=human_virtual_x;
                    human_path.start_y=human_virtual_y;
                    human_path.second_leg_pending=false;
                    human_leg_continue=true;
                    human_leg(next_x,next_y,next_steps,next_curve);
                    human_path.next_due=now+random_range_u32(12u,45u);
                } else if(human_path.phase==HUMAN_PATH_MOVE&&
                   human_path.correction_steps) {
                    int32_t current_x=human_path.start_x+human_path.leg_x;
                    int32_t current_y=human_path.start_y+human_path.leg_y;
                    int32_t correction_x=human_path.target_x-current_x;
                    int32_t correction_y=human_path.target_y-current_y;
                    uint16_t correction_steps=human_path.correction_steps;
                    human_path.phase=HUMAN_PATH_CORRECT;
                    human_path.correction_steps=0u;
                    human_path.flick_chance=0u;
                    human_path.wander_amp=0u;
                    human_leg_continue=true;
                    human_leg_curve_min=human_leg_curve_max=8;
                    human_leg(correction_x,correction_y,correction_steps,8);
                    human_path.next_due=now+random_range_u32(70u,160u);
                } else {
                    human_virtual_x=human_path.target_x;
                    human_virtual_y=human_path.target_y;
                    human_side_lock=0;
                    human_last_move_end=now;
                    human_path.phase=HUMAN_PATH_AFTER;
                    human_path.next_due=now+human_path.after_ms;
                }
            } else {
                uint32_t pause=human_path.point_pending?
                    HUMAN_SUBSTEP_INTERVAL_MS:human_path.step_delay_ms;
                if(human_path.speed_cap)pause=0u;
                if(human_path.warmup_steps&&
                   human_path.step<human_path.warmup_steps)
                    pause=pause*8u/5u+1u;
                if(human_path.mid_pause_ms&&
                   human_path.step>=human_path.mid_pause_step) {
                    human_path.speed_pauses+=human_path.mid_pause_ms;
                    pause+=human_path.mid_pause_ms;
                    human_path.mid_pause_ms=0u;
                }
                human_path.next_due=now+pause;
            }
            return;
        } else if (!strcmp(rx,"OK|MMOVE")) {
            completion_lane=lane; completion_pending=true;
        } else { set_reply_fault(rx); return; }
        pending_payload[0]=0; state=ARM_IDLE; return;
    }
    if (state==ARM_SOUND_ARM&&!strcmp(rx,"OK|ASND")) {
        pending_payload[0]=0; state=ARM_IDLE; sound_active=true; return;
    }
    if (state==ARM_SOUND_CANCEL&&!strcmp(rx,"OK|ASNDCANCEL")) {
        pending_payload[0]=0;state=ARM_IDLE;return;
    }
    if (state==ARM_HALT&&!strcmp(rx,"OK|HALT")) {
        pending_payload[0]=0; halt_supersedes_move=false; state=ARM_IDLE; return;
    }
    if (state==ARM_IDLE&&!strcmp(rx,"OK|HALT")) return;
    if (state==ARM_HALT&&!strncmp(rx,"ERR|ABORTED|",12)) {
        pending_payload[0]=0; state=ARM_IDLE; return;
    }
    if ((!strcmp(rx,"ERR|CKSUM")||!strcmp(rx,"ERR|NOFRAME"))&&retry_pending(now)) return;
    if (!strncmp(rx,"ERR|",4)) {
        if (state==ARM_MOVE&&
           (lane==ARM_LIVE_LANE||lane==ARM_INTERNAL_LANE)) {
            if(lane==ARM_LIVE_LANE){
                snprintf(live_reply,sizeof(live_reply),"%s",rx);
                live_reply_pending=true;
            }
            pending_payload[0]=0;state=ARM_IDLE;return;
        }
        set_reply_fault(rx); return;
    }
    set_reply_fault(rx);
}

bool arm_uart_mouse_service(uint32_t now, uint8_t *completed_lane_out) {
    while (tx_pos<tx_len&&uart_is_writable(ARM_UART)) uart_putc_raw(ARM_UART,tx[tx_pos++]);
    if (tx_pos==tx_len) tx_len=tx_pos=0;
    /* Never truncate a frame already handed to UART. Once its remaining
     * bytes are queued, send HALT without waiting for a motion ACK/retry. */
    if (halt_supersedes_move && halt_pending && state==ARM_MOVE && !tx_len) {
        halt_pending=false;
        pending_payload[0]=0;
        if (!queue_payload("HALT",now,ARM_HALT)) set_fault("halt-frame");
    }
    while (uart_is_readable(ARM_UART)) {
        char c=(char)uart_getc(ARM_UART);
        if (c=='\r') continue;
        if (c=='\n') { if (rx_len) { handle_line(now); rx_len=0; } continue; }
        if (rx_len+1u>=sizeof(rx)) { set_fault("arm rx overflow"); break; }
        rx[rx_len++]=c;
    }
    if (state!=ARM_IDLE&&state!=ARM_FAULT&&reached(now,deadline)) {
        if (halt_supersedes_move && halt_pending && state==ARM_MOVE)
            set_fault("stop-tx-timeout");
        else if (!retry_pending(now)) set_fault("ack-timeout");
    }
    if (state==ARM_IDLE&&halt_pending) {
        halt_pending=false; sound_pending=sound_active=false;
        if (!queue_payload("HALT",now,ARM_HALT)) set_fault("halt-frame");
    }
    if (state==ARM_IDLE&&sound_pending&&!queue_sound(now)) set_fault("sound-frame");
    if (state==ARM_IDLE&&!sound_pending&&deferred_mouse_pending&&
        !queue_deferred_mouse(now)) set_fault("deferred-mouse-frame");
    if(state==ARM_IDLE&&!sound_pending&&!deferred_mouse_pending&&
       human_path.phase!=HUMAN_PATH_IDLE&&reached(now,human_path.next_due)) {
        if(human_path.phase==HUMAN_PATH_BEFORE)
            human_path.phase=HUMAN_PATH_MOVE;
        if(human_path.phase==HUMAN_PATH_AFTER) {
            completion_lane=human_path.lane;completion_pending=true;
            if(human_path.speed_cap) {
                uint32_t elapsed=now-human_path.speed_started;
                printf("EVT|MOUSE|mode=%u|source=%u|cap=%u|target=%u|reports=%lu|path_milli_px=%lu|elapsed_ms=%lu|mid_pause_ms=%lu|before_ms=%lu|after_ms=%lu|idle_ms=%lu\n",
                    human_path.speed_mode,human_path.profile_source,human_path.speed_cap,human_path.speed_target,
                    (unsigned long)human_path.speed_reports,(unsigned long)human_path.speed_path_milli,
                    (unsigned long)elapsed,(unsigned long)human_path.speed_pauses,
                    (unsigned long)human_path.speed_before,(unsigned long)human_path.speed_after,(unsigned long)human_path.speed_idle);
            }
            human_path.phase=HUMAN_PATH_IDLE;
        } else {
            if(human_path.speed_cap) {
                if(!human_path.paced_pending) {
                    if(!human_path_command(human_path.paced_command,sizeof(human_path.paced_command))) {
                        set_fault("human-mouse-frame"); return false;
                    }
                    long dx=0,dy=0;
                    if(sscanf(human_path.paced_command+6,"%ld,%ld",&dx,&dy)!=2) {
                        set_fault("human-speed-frame"); return false;
                    }
                    uint32_t squared=(uint32_t)(dx*dx+dy*dy);
                    uint32_t ceil_length=isqrt_u32(squared);
                    if(ceil_length*ceil_length<squared)++ceil_length;
                    uint32_t phase=human_path.steps?human_path.step*100u/human_path.steps:50u;
                    uint32_t shape=phase<20u||phase>80u?75u:100u;
                    uint32_t instantaneous=human_path.speed_target*shape/100u;
                    if(!instantaneous)instantaneous=1u;
                    uint32_t interval=(ceil_length*1000u+instantaneous-1u)/instantaneous;
                    human_path.next_due=human_path.speed_last_sent+interval;
                    human_path.speed_path_milli+=isqrt_u32(squared*1000000u);
                    human_path.paced_pending=true;
                }
                if(reached(now,human_path.next_due)) {
                    if(!queue_payload(human_path.paced_command,now,ARM_MOVE))set_fault("human-mouse-frame");
                    else {
                        lane=human_path.lane;human_path.paced_pending=false;
                        human_path.speed_last_sent=now;++human_path.speed_reports;
                    }
                }
            } else {
                char command[40];
                if(!human_path_command(command,sizeof(command))||!queue_payload(command,now,ARM_MOVE))set_fault("human-mouse-frame");
                else lane=human_path.lane;
            }
        }
    }
    if (sound_active&&reached(now,sound_deadline+ARM_ACK_TIMEOUT_MS)) {
        sound_active=false; sound_event_detected=false; sound_event_pending=true; sound_peak=0;
    }
    if (completion_pending&&completed_lane_out) {
        *completed_lane_out=completion_lane; completion_pending=false; return true;
    }
    return false;
}
bool arm_uart_sound_take(uint16_t *profile, bool *detected, uint16_t *peak) {
    if (!sound_event_pending||!profile||!detected||!peak) return false;
    *profile=sound_profile; *detected=sound_event_detected; *peak=sound_peak;
    sound_event_pending=false; return true;
}
void arm_uart_mouse_release_all(uint32_t now) {
    if (state==ARM_FAULT || state==ARM_HALT) return;
    if (state==ARM_PROBE) return;
    if (state==ARM_MOVE && lane!=ARM_LIVE_LANE &&
       lane!=ARM_INTERNAL_LANE) {
        completion_lane=lane; completion_pending=true;
    }
    if(human_path.phase!=HUMAN_PATH_IDLE) {
        completion_lane=human_path.lane;completion_pending=true;
        human_path.phase=HUMAN_PATH_IDLE;
    }
    deferred_mouse_pending=false; sound_pending=sound_active=false;
    sound_result_latched=false;
    if (state==ARM_MOVE) {
        halt_supersedes_move=true;
        /* A frame not yet handed to the UART can be dropped, even when it is
         * a retry. A previously delivered original may still have executed. */
        if (tx_len>0u && tx_pos==0u) tx_len=tx_pos=0u;
        if (tx_len>0u) {
            halt_pending=true; /* finish the partial frame before HALT */
            return;
        }
        pending_payload[0]=0;
        if (!queue_payload("HALT",now,ARM_HALT)) set_fault("halt-frame");
        return;
    }
    if (state==ARM_IDLE) {
        if (!queue_payload("HALT",now,ARM_HALT)) set_fault("halt-frame");
    } else halt_pending=true;
}
void arm_uart_mouse_discard_completion(void){completion_pending=false;}
bool arm_uart_mouse_busy(void) {
    return state!=ARM_IDLE||completion_pending||
           human_path.phase!=HUMAN_PATH_IDLE;
}
bool arm_uart_mouse_releasing(void) { return state==ARM_HALT || (halt_supersedes_move && halt_pending); }
bool arm_uart_sound_active(void) { return sound_pending||sound_active||state==ARM_SOUND_ARM||state==ARM_SOUND_CAL; }
bool arm_uart_mouse_faulted(void) { return state==ARM_FAULT; }
const char *arm_uart_mouse_fault(void) { return fault_text[0] ? fault_text : "none"; }
bool arm_uart_mouse_ready(void) { return arm_ready && state != ARM_FAULT; }
const char *arm_uart_mouse_version(void) { return arm_version; }
bool arm_uart_host_usb_seen(void){return host_usb_seen;}
ArmHostUsbState arm_uart_host_usb_state(void){return host_usb_state;}
