#include <stdio.h>
#include <string.h>
#include <stdbool.h>
#include "Motor_Controll.h"
#include "Detection_Logic.h"   /* Detection_suppress_audio_until() */
#include "stat.h"
#include "cyhal_pwm.h"
#include "RTC.h"
#include "Share.h"
#include <FreeRTOS.h>
#include <task.h>

#define MOTOR_PIN P9_4
#define MOTOR_RUNTIME_THRESHOLD 1
#define MOTOR_Hz 500
#define SHAKE_ROUND 6

cyhal_pwm_t motor_pwm;
bool MOTOR_STATUS ;
int MOTOR_RUNTIME = 0;
float intensity = 60.0f; // เริ่มที่ LV1
int now;
bool is_processing = false;
int shake_count = 0;
bool pulse_finish = false;
static uint32_t off_start_time = 0;
bool is_haptic_enabled = true;


typedef enum{
    LV1,
    LV2,
    LV3,
    LV4,
    LV5
}LEVEL_STATE;

LEVEL_STATE LEVEL = LV1;

void MOTOR_SETUP(){
    
    cyhal_pwm_init(&motor_pwm, MOTOR_PIN, NULL);

    cyhal_pwm_set_duty_cycle(&motor_pwm, 0.0f, MOTOR_Hz);

   
    cyhal_pwm_start(&motor_pwm);
}
// ON motor with set pwm intensity
void MOTOR_ON(uint32_t MCU_TIMER){
    
    now = MCU_TIMER;

    // เช็กเพิ่มว่า is_haptic_enabled ต้องเป็น true ถึงจะจ่ายไฟให้ PWM
    if(MOTOR_STATUS == false && is_haptic_enabled == true){
        cyhal_pwm_set_duty_cycle(&motor_pwm, intensity, MOTOR_Hz);
        MOTOR_STATUS = true;
        MOTOR_RUNTIME = MCU_TIMER;
    }
}
// Off motor after certain time
void MOTOR_OFF(uint32_t MCU_TIMER){
    if(MOTOR_STATUS == true){
        
        if((MCU_TIMER - MOTOR_RUNTIME) >= MOTOR_RUNTIME_THRESHOLD){
            cyhal_pwm_set_duty_cycle(&motor_pwm, 0.0f, MOTOR_Hz);   
            MOTOR_STATUS = false;        
            MOTOR_RUNTIME = 0;
        }
    
    }
}

void MOTOR_PLUSE(uint32_t MCU_TIMER){
    if (is_haptic_enabled == false) {
        pulse_finish = true;
        shake_count = 0;
        DEBUG_LOG("Motor is disabled.\n");
        return;
    }

    /* On the first pulse of a new shake sequence, suppress audio for the
     * full shake window + a 2-s post-shake tail. Motor vibration couples
     * back into the mic and the model classifies it as snore, which makes
     * the post-haptic posture validation think the user failed instantly.
     * SHAKE_ROUND pulses x ~1 s each + 2 s tail. */
    if (shake_count == 0 && off_start_time == 0) {
        uint32_t now_up = (uint32_t)(xTaskGetTickCount() / configTICK_RATE_HZ);
        Detection_suppress_audio_until(now_up + SHAKE_ROUND + 2u);
    }

    if (off_start_time == 0) off_start_time = MCU_TIMER;

    if ((MCU_TIMER - off_start_time) >= 1) {
        off_start_time = MCU_TIMER;  // ← reset เป็น current time ไม่ใช่ 0

        if (MOTOR_STATUS == true) {
            // กำลัง ON อยู่ → ปิด
            cyhal_pwm_set_duty_cycle(&motor_pwm, 0.0f, MOTOR_Hz);
            MOTOR_STATUS = false;
        } else {
            // กำลัง OFF อยู่ → เปิด แล้วนับ
            shake_count++;
            if (shake_count <= SHAKE_ROUND) {
                MOTOR_ON(MCU_TIMER);
                DEBUG_LOG("Shake %d\n", shake_count);
            } else {
                pulse_finish = true;
                shake_count = 0;
            }
        }
    }
}

// Check level status and adjust level when button is clicked
void ADJUSTMENT(uint32_t MCU_TIMER){
 switch (LEVEL)
 {
 case LV1:
    intensity = 60.0f;

    break;
 case LV2:
    intensity = 70.0f;
  
    break;
 case LV3:
    intensity = 80.0f;
   
    break;
 case LV4:
    intensity = 90.0f;
   
    break;
 case LV5:
    intensity = 100.0f;
    
    break;
 
 
 
 }
}
// Increase level when user fail to change posture after motor is triggered
void increaseLVL(uint32_t MCU_TIMER, bool is_manual) {
    if (LEVEL == LV1) {
        LEVEL = LV2;
        DEBUG_LOG("Change to LV2");
    } else if (LEVEL == LV2) {
        LEVEL = LV3;
        DEBUG_LOG("Change to LV3");
    } else if (LEVEL == LV3) {
        LEVEL = LV4;
        DEBUG_LOG("Change to LV4");
    } else if (LEVEL == LV4) {
        LEVEL = LV5;
        DEBUG_LOG("Change to LV5");
    } else if (LEVEL == LV5) {
        // --- จุดตัดสินใจสำคัญของมึงอยู่ตรงนี้ ---
        if (is_manual) {
            LEVEL = LV1; // ถ้าคนกด ให้วนกลับไป 1
            DEBUG_LOG("Manual: Cycle back to LV1");
        } else {
            LEVEL = LV5; // ถ้า AI สั่ง ให้ค้างไว้ที่ 5
            DEBUG_LOG("Auto: Stay at LV5 (Maxed)");
        }
    }
    
    ADJUSTMENT(MCU_TIMER); // อัปเดตค่ามอเตอร์
    app_bt_notify_haptic_level((uint8_t)LEVEL);
}

void snore_set_haptic_level(uint8_t ble_level) {
    // 1. ดักจับ Error กันเหนียว (แอปควรส่งมาแค่ 0-4)
    if (ble_level > 4) {
        ble_level = 4; 
    }

    // 2. แปลงค่า 0-4 ให้เป็น LV1-LV5 (Enum ใน C เริ่มจาก 0 อยู่แล้ว จับยัดได้เลย)
    LEVEL = (LEVEL_STATE)ble_level;

    // 3. เรียกฟังก์ชันปรับความแรงมอเตอร์ (ADJUSTMENT ไม่ได้ใช้ค่าเวลาจริง เลยโยน 0 ไปก่อนได้)
    ADJUSTMENT(0);
    app_bt_notify_haptic_level(ble_level);
    // 4. Print ลง Debug เพื่อยืนยัน
    DEBUG_LOG("[BLE] App changed Haptic Level to LV%d (%d%%)\n", ble_level + 1, (int)intensity);
}

void snore_set_haptic_enabled(bool enabled) {
    is_haptic_enabled = enabled;
    DEBUG_LOG("[BLE] Haptic Motor %s\n", enabled ? "ENABLED" : "DISABLED");
}

// Motor_Controll.c
void snore_haptic_test_buzz(void) {
    if (!is_haptic_enabled) return;
    uint32_t now = (uint32_t)xTaskGetTickCount();
    MOTOR_ON(now);
    vTaskDelay(pdMS_TO_TICKS(500));
    cyhal_pwm_set_duty_cycle(&motor_pwm, 0.0f, MOTOR_Hz);
    MOTOR_STATUS = false;
}
void snore_haptic_level_sync(void) {
    app_bt_sync_haptic_level_attr((uint8_t)LEVEL);
}