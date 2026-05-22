#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include "Detection_Logic.h"
#include "Motor_Controll.h"
#include "stat.h"
#include "RTC.h"
#include "Share.h"


#define Snoring_Period 2
#define Window 60
#define Cooldown 10
#define Validation 15
/* DELAY was 10 s in the friend's original code. Episode merging now uses
 * SNORE_EPISODE_GAP_S (15 s, from Detection_Logic.h) so brief inter-breath
 * pauses don't split a single snore episode into many short events. */
#define DELAY SNORE_EPISODE_GAP_S


//For config how many times


//define var


static uint32_t window_start = 0;
static uint32_t last_snore = 0;
uint32_t total_duration = 0;
int snore_duration = 0;
int Total_Snore=0;
uint8_t snore_history[Window] = {0};
int is_snore = 0;
int current = 0;
bool POSTURE_CON = false;
int start = 0;
int current_con = 0;
bool POSTURE_FLAG = false;
bool First_time = true;
int Shake_times = 6;
uint32_t last_update_time = 0;
evt_motor_trig motor_box;

/*Slding window function to detect snoring and trigger motor if snoring is detected 
for a certain period of time. It also has a cooldown period to prevent multiple triggers in a short time. */
bool Snore_sliding (const char* label,uint32_t MCU_TIMER){
    if (MCU_TIMER == last_update_time) {
        return false; 
    }
    last_update_time = MCU_TIMER; // บันทึกเวลาที่เพิ่งอัปเดตไป
    
    
   if(First_time == false){
    if(MCU_TIMER - window_start < Cooldown){
        DEBUG_LOG("cooldown %ld\n", (MCU_TIMER - window_start));
        return false; 
    }
   }
   
    if(strcmp(label,"snore")==0){
           is_snore = 1;
       }
       else{
           is_snore = 0;
       }

    snore_history[current] = is_snore ;
    current++;

    if(current >= Window){
        current = 0; 
    }
   
    Total_Snore = 0;
    for(int i = 0 ; i<Window ; i++){
        Total_Snore = Total_Snore + snore_history[i];    
    }
    if(Total_Snore >= Snoring_Period){
        POSTURE_CON = true; //
        First_time = false;
        
        memset(snore_history , 0 ,sizeof(snore_history));
        Total_Snore = 0;
        current = 0;
        window_start = MCU_TIMER;
        DEBUG_LOG("Reach Theshold, Trigger Motor\n");
        return true;
    
    }
    return false;
}
/*The POSTURE_CONFIRMATION function is used to confirm if the user has changed their posture after the motor is triggered, 
and it checks the AI prediction to determine if the user has successfully changed their posture or not.*/

void POSTURE_CONFIRMATION(const char* label , uint32_t MCU_TIMER) {

   if(POSTURE_CON == true && pulse_finish == true){
            if(POSTURE_FLAG == false){
                if (strcmp(label, "snore") != 0) {
                    current_con = MCU_TIMER;
                    POSTURE_FLAG = true;
                }
                return;
            }
        
            if(strcmp(label,"snore")==0){
                //fail
                POSTURE_CON = false;
                POSTURE_FLAG = false;
                Log_Motor_Intervention_Result(false, MCU_TIMER);
                increaseLVL(MCU_TIMER, false);
                DEBUG_LOG("Fail\n");
            }
            if(strcmp(label,"snore")!=0){
                if((MCU_TIMER - current_con) >= Validation){
                    //Success
                    POSTURE_CON = false;
                    POSTURE_FLAG = false;
                    Log_Motor_Intervention_Result(true, MCU_TIMER);
                    DEBUG_LOG("Success\n");
                }
            }
    }
}

void SNORE_DURA(const char* label , uint32_t MCU_TIMER){

    if(strcmp(label,"snore")==0){
        if (snore_duration == 0) {
            snore_duration = MCU_TIMER;

            }
            last_snore = MCU_TIMER;

    }

    else if(strcmp(label,"snore")!=0){

            if(snore_duration != 0  && MCU_TIMER - last_snore >= DELAY){

               total_duration = last_snore - snore_duration;

               /* Cap to uint8_t-safe range used by the BLE wire packet. */
               if (total_duration > SNORE_EPISODE_MAX_DUR_S){
                   total_duration = SNORE_EPISODE_MAX_DUR_S;
               }

               /* Discard sub-threshold episodes (single-frame model
                * misclassifications, etc.). */
               if (total_duration >= SNORE_EPISODE_MIN_DUR_S){
                   DEBUG_LOG("Snore episode: %lu seconds\n",
                             (unsigned long)total_duration);
                   /* Pass the episode-start timestamp, not the close time. */
                   Logging(snore_duration, 0, (int)total_duration);
               } else {
                   DEBUG_LOG("Discarding %lu-s episode (< %u s)\n",
                             (unsigned long)total_duration,
                             SNORE_EPISODE_MIN_DUR_S);
               }
               snore_duration = 0;
                }

            }
}

/* Post-haptic audio-suppression window. Motor_Controll.c calls
 * Detection_suppress_audio_until() right after firing the motor; Audio_task
 * uses Detection_is_audio_suppressed() to coerce frames during the window
 * back to "silent" so motor vibration is not classified as snoring. */
static uint32_t s_audio_suppress_until_up = 0;

void Detection_suppress_audio_until(uint32_t until_uptime_s){
    s_audio_suppress_until_up = until_uptime_s;
}

bool Detection_is_audio_suppressed(uint32_t now_uptime_s){
    return now_uptime_s < s_audio_suppress_until_up;
}
    


    
