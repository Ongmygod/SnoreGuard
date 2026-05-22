#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include "Motor_Controll.h"
#include "stat.h"
#include "RTC.h"
#include "Share.h"


#define Snoring_Period 2
#define Window 60
#define Cooldown 10
#define Validation 15
#define DELAY 10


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
            last_snore = MCU_TIMER;\
           
    }
    
    else if(strcmp(label,"snore")!=0){
        
            if(snore_duration != 0  && MCU_TIMER - last_snore >= DELAY){

               total_duration = last_snore - snore_duration;
               DEBUG_LOG("Snore duration: %ld seconds\n", total_duration);
               Logging(MCU_TIMER,0,total_duration);
               snore_duration = 0;
                

                }
            
            }
}
    


    
