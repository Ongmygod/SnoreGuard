#include "cy_pdl.h"
#include "cybsp.h"
#include <stdio.h>
#include "cy_retarget_io.h"
#include "RTC.h"
#include <time.h>
#include "cyhal_rtc.h"
#include "Share.h"
#include "stat.h"

cyhal_rtc_t rtc_obj;


//Show unix time when bluetooth is synced
void RTC_Init_Start(uint32_t initial_unix) {
    // 1. เริ่มต้น Hardware RTC
    cy_rslt_t rslt = cyhal_rtc_init(&rtc_obj);
    
    if (rslt == CY_RSLT_SUCCESS) {
        // 2. แปลง Unix Timestamp เป็นโครงสร้าง tm (วัน/เดือน/ปี)
        time_t raw_time = (time_t)initial_unix;
        struct tm *time_info = localtime(&raw_time);

        // 3. เขียนเวลาลงไปใน Hardware RTC
        cyhal_rtc_write(&rtc_obj, time_info);
    }
}
uint32_t RTC_Get_Unix(void) {
    struct tm current_time;
    // อ่านเวลาจาก Hardware RTC
    if (cyhal_rtc_read(&rtc_obj, &current_time) == CY_RSLT_SUCCESS) {
        // แปลงกลับเป็น Unix Timestamp (วินาที)
        return (uint32_t)mktime(&current_time);
    }
    return 0;
}

// ฟังก์ชันใหม่สำหรับ Sync เวลาและแก้ Log ย้อนหลัง
void RTC_Sync_And_Rebase(uint32_t new_unix_time) {
    uint32_t old_unix_time = RTC_Get_Unix(); // ดึงเวลา "เอ๋อๆ" ปัจจุบัน (เช่น วินาทีที่ 120 ตั้งแต่เปิดเครื่อง)
    int32_t offset = new_unix_time - old_unix_time;

    // 1. อัปเดต Hardware RTC ให้เป็นเวลาจริงที่แอปส่งมา
    RTC_Init_Start(new_unix_time); 

    // 2. เรียกฟังก์ชัน Rebase ใน stat.c (ที่มึง include ไว้ใน main.c)
    // เพื่อวิ่งไปบวกเวลาให้พวก Log ที่มึงเคยบันทึกไว้ก่อนจะเชื่อมต่อแอป
    Rebase_Stat_Logs(offset); 
    
    DEBUG_LOG("System Time Synced. Offset: %ld", offset);
}