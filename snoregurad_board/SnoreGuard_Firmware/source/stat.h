// stat.h
#ifndef STAT_H
#define STAT_H
#include <stdint.h>
#include <stdbool.h>

#define Max 200
// ฟอร์มใหม่ที่มึงต้องการ
typedef struct {
   uint32_t unix;
   uint8_t shake;
   uint8_t success;
   uint8_t fail;
   uint8_t snore_duration;
} SnoreReport_t;

typedef struct {
    uint32_t Total_Shake;
    int Val_Success;
    int Val_Fail;
    int Snore;

    SnoreReport_t Reports[Max]; // เปลี่ยนมาเก็บในรูปแบบ Report
    int cursor;
} SnoreStats_t;

extern SnoreStats_t Stats;


void Val_Check(bool Success, uint32_t Time);
void Motor_Check(uint32_t Time);
void Log_Motor_Intervention_Result(bool success, uint32_t Time);
void Show_Stats_Logs(void);
void Logging(uint32_t Time, int Type,int Duration);
void Sync_Logs_To_App(void);
void Rebase_Stat_Logs(int32_t offset);
void Generate_Night_Dummy_Data(uint32_t start_timestamp, uint32_t end_timestamp);

#endif