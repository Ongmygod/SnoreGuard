#include "stat.h"
#include "stat_flash.h"
#include <stdio.h>
#include "Share.h"
#include "FreeRTOS.h"
#include "task.h"
#include <stdlib.h>
#include <time.h>

extern void Send_Log_To_App(uint32_t timestamp, uint8_t duration_s, uint8_t haptic_success, uint8_t haptic_flag);
extern void app_bt_sync_complete_pending_ack(void);
SnoreStats_t Stats = {0, 0, 0, 0, {{0, 0, 0, 0, 0}}, 0}; 

void Logging(uint32_t Time, int Type,int Duration) {
    // 1. เก็บค่า Unix Time
    Stats.Reports[Stats.cursor].unix = Time;
    Stats.Reports[Stats.cursor].snore_duration = Duration; 
    
    // 2. เคลียร์ค่าเก่าในช่อง Shake, Success, Fail ให้เป็น 0 ก่อน
    Stats.Reports[Stats.cursor].shake = 0;
    Stats.Reports[Stats.cursor].success = 0;
    Stats.Reports[Stats.cursor].fail = 0;
    

    // 3. เช็ค Type เพื่อเลือกติ๊กช่องที่ต้องการ (1 = Success, 2 = Failed, 3 = Motor_Shake)
    if (Type == 1) {
        Stats.Reports[Stats.cursor].success = 1;
    } else if (Type == 2) {
        Stats.Reports[Stats.cursor].fail = 1;
    } else if (Type == 3) {
        Stats.Reports[Stats.cursor].shake = 1;
    }

    // เลื่อนตำแหน่ง Cursor แบบวงกลม (Circular Buffer) เหมือนเดิม
    Stats.cursor = (Stats.cursor + 1) % Max;

    // Persist ลง flash ทันที ป้องกันข้อมูลหายถ้า power off
    stat_flash_save();
}


void Val_Check(bool Success , uint32_t Time){
    if(Success == true){
    Stats.Val_Success++;
    Logging(Time,1,0);
   
    }
    else if (Success != true)
    {
    Stats.Val_Fail++;
    Logging(Time,2,0);
    }
}

void Motor_Check(uint32_t Time){
    Stats.Total_Shake++;
    Logging(Time,3,0);
}

// NEW FUNCTION: Log motor intervention with result in single entry
// This combines motor trigger (shake=1) with success/fail status (success=1/0)
void Log_Motor_Intervention_Result(bool success, uint32_t Time) {
    if(success == true) {
        Stats.Val_Success++;
    } else {
        Stats.Val_Fail++;
    }
    
    // Create single log entry with both shake=1 (motor triggered) and success/fail
    Stats.Reports[Stats.cursor].unix = Time;
    Stats.Reports[Stats.cursor].shake = 1;              // Motor was triggered
    Stats.Reports[Stats.cursor].success = success ? 1 : 0;  // Success status
    Stats.Reports[Stats.cursor].fail = success ? 0 : 1;     // Failure status
    Stats.Reports[Stats.cursor].snore_duration = 0;
    
    Stats.cursor = (Stats.cursor + 1) % Max;

    // Persist ลง flash ทันที ป้องกันข้อมูลหายถ้า power off
    stat_flash_save();
}


// เพิ่มฟังก์ชันนี้ลงใน stat.c
void Show_Stats_Logs(void) {

   
        DEBUG_LOG("\n--- SNORE REPORT TABLE ---\n");
        DEBUG_LOG("Unix Timestamp | Shake | Success | Snore Duration\n");
        DEBUG_LOG("--------------------------------------------------------\n");

        for (int i = 0; i < Max; i++) {
            if (Stats.Reports[i].unix != 0) { // เช็คว่ามีข้อมูลไหม
                DEBUG_LOG("%14lu | %5d | %7d | %5d\n", 
                       Stats.Reports[i].unix, 
                       Stats.Reports[i].shake, 
                       Stats.Reports[i].success, 
                       Stats.Reports[i].snore_duration);
            }
        }
    
    
}
void Sync_Logs_To_App(void) {
    DEBUG_LOG("\n[BLE] Starting Morning Sync to App...\n");
    int sent_count = 0;
    
    for (int i = 0; i < Max; i++) {
        if (Stats.Reports[i].unix != 0) { // คัดเฉพาะแถวที่มีการบันทึกข้อมูลแล้ว
            
            // ดึงข้อมูลออกมาแปลงเป็น uint8_t ให้ตรงกับขนาดแพ็กเกจ
            uint32_t ts = Stats.Reports[i].unix;
            uint8_t dur = (uint8_t)Stats.Reports[i].snore_duration;
            uint8_t succ = (uint8_t)Stats.Reports[i].success;
            uint8_t flag = (uint8_t)Stats.Reports[i].shake;

            // เรียกฟังก์ชันส่ง BLE
            Send_Log_To_App(ts, dur, succ, flag);
            sent_count++;
            
            // ⚠️ วิศวกรต้องรู้: ห้ามส่งยิงรัวๆ เด็ดขาด! 
            // ต้องหน่วงเวลาให้ Bluetooth Stack ส่งข้อมูลขึ้นเสาอากาศทัน ไม่งั้น Buffer เต็มแล้วบอร์ดจะค้าง
            vTaskDelay(pdMS_TO_TICKS(30)); 
        }
    }
    DEBUG_LOG("[BLE] Morning Sync Completed. Total %d packets sent.\n", sent_count);

    /* Do NOT clear here. The app writes 0x01 to Sync Ack after inserting
     * all events into SQLite, and only then does the GATT handler clear
     * Stats + flash. This preserves the night's data if the app crashes
     * or disconnects mid-sync. */
    app_bt_sync_complete_pending_ack();
}
void Rebase_Stat_Logs(int32_t offset) {
    for (int i = 0; i < Max; i++) {
        // เช็กก่อนว่าตำแหน่งนี้มีข้อมูลบันทึกไว้จริงไหม (unix ต้องไม่เป็น 0)
        if (Stats.Reports[i].unix != 0) {
            // บวกค่าความต่างของเวลาเข้าไปเพื่อให้กลายเป็น Unix Timestamp ที่ถูกต้อง
            Stats.Reports[i].unix += offset;
        }
    }
    DEBUG_LOG("[STAT]: Rebased all logs with offset %ld", offset);

    // บันทึก timestamp ที่ rebase แล้วลง flash ด้วย
    stat_flash_save();
}

void Generate_Night_Dummy_Data(uint32_t start_timestamp, uint32_t end_timestamp) {
    DEBUG_LOG("\n[DUMMY DATA] Generating night dummy data from %lu to %lu...\n", start_timestamp, end_timestamp);

    srand(time(NULL)); // Seed the random number generator

    uint32_t current_time = start_timestamp;
    while (current_time < end_timestamp) {
        // Random interval between 5 to 15 minutes (300 to 900 seconds)
        uint32_t interval = (rand() % 600) + 300; // 5 to 15 minutes in seconds

        current_time += interval;

        if (current_time >= end_timestamp) {
            break;
        }

        int event_type = rand() % 2; // 0 for snore, 1 for shake

        if (event_type == 0) { // Snore event
            uint8_t snore_duration = (rand() % 26) + 5; // 5 to 30 seconds
            Logging(current_time, 1, snore_duration); // Type 1 for success (snore detection)
            
        } else { // Shake event (Motor_Check)
            Motor_Check(current_time); // This calls Logging with Type 3 for shake
            
        }
    }
    DEBUG_LOG("[DUMMY DATA] Dummy data generation complete.\n");
}