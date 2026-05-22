#ifndef MOTOR_CONTROLL_H
#define MOTOR_CONTROLL_H

#include "cyhal.h"
#include "cybsp.h"
#include "cyhal_pwm.h"
#include <stdint.h>
#include "app_bt_gatt_handler.h"
extern bool pulse_finish;

void MOTOR_SETUP();
void MOTOR_ON(uint32_t my_time);
void MOTOR_OFF(uint32_t my_time);
void ADJUSTMENT(uint32_t MCU_TIMER);
void increaseLVL(uint32_t MCU_TIMER, bool is_manual);
void MOTOR_PLUSE(uint32_t MCU_TIMER);
void snore_set_haptic_level(uint8_t ble_level);
void snore_set_haptic_enabled(bool enabled);
void snore_haptic_test_buzz(void);
#endif
