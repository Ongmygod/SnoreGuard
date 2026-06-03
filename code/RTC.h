#ifndef RTC_H
#define RTC_H
#define UNIX 1772085500

#include <stdint.h>




void RTC_Init_Start(uint32_t initial_unix);
uint32_t RTC_Get_Unix(void);
void RTC_Sync_And_Rebase(uint32_t new_unix_time);

#endif 