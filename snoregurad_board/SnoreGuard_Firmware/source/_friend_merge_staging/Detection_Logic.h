#include<stdint.h>
#include <stdbool.h>
#include "Motor_Controll.h"

#ifndef DERECTION_LOGIC_H    
#define DERECTION_LOGIC_H    




bool Snore_sliding(const char* label,uint32_t MCU_TIMER);
void POSTURE_CONFIRMATION(const char* label , uint32_t MCU_TIMER);
void SNORE_DURA(const char* label , uint32_t MCU_TIMER);

#endif