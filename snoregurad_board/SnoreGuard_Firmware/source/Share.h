#ifndef SHARE_H
#define SHARE_H

#include <stdint.h>
#include <stdbool.h>
#define DEBUG_MSG_MAX_LEN 64

void DEBUG_LOG(const char *fmt, ...);

extern int shake_count;
//Audio.c------>Detection_Logic.c
typedef struct {
    char label[16];   // "snore", "noise"
    
} evt_ai_result;


typedef struct {
    int trigger; // 1 = สั่น, 0 = หยุด
    
} evt_motor_trig;

typedef struct {
    char message[DEBUG_MSG_MAX_LEN];
} evt_debug_msg;

typedef enum {
    EVT_NONE,
    EVT_BUT1,
    EVT_BUT2,
    EVT_BOTH
} evt_button;

typedef struct {
    evt_button type;
} evt_btn_msg;

extern bool is_haptic_enabled ;

#endif
