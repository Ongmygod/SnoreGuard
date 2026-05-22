/******************************************************************************
* File Name:   main.c
*
* Description: This is the main file for mtb-example-ml-deepcraft-deploy-audio
* Code Example.
*
* Related Document: See README.md
*
*
*******************************************************************************
* Copyright 2024-2025, Cypress Semiconductor Corporation (an Infineon company) or
* an affiliate of Cypress Semiconductor Corporation.  All rights reserved.
*
* This software, including source code, documentation and related
* materials ("Software") is owned by Cypress Semiconductor Corporation
* or one of its affiliates ("Cypress") and is protected by and subject to
* worldwide patent protection (United States and foreign),
* United States copyright laws and international treaty provisions.
* Therefore, you may use this Software only as provided in the license
* agreement accompanying the software package from which you
* obtained this Software ("EULA").
* If no EULA applies, Cypress hereby grants you a personal, non-exclusive,
* non-transferable license to copy, modify, and compile the Software
* source code solely for use in connection with Cypress's
* integrated circuit products.  Any reproduction, modification, translation,
* compilation, or representation of this Software except as specified
* above is prohibited without the express written permission of Cypress.
*
* Disclaimer: THIS SOFTWARE IS PROVIDED AS-IS, WITH NO WARRANTY OF ANY KIND,
* EXPRESS OR IMPLIED, INCLUDING, BUT NOT LIMITED TO, NONINFRINGEMENT, IMPLIED
* WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE. Cypress
* reserves the right to make changes to the Software without notice. Cypress
* does not assume any liability arising out of the application or use of the
* Software or any product or circuit described in the Software. Cypress does
* not authorize its products for use in any products where a malfunction or
* failure of the Cypress product may reasonably be expected to result in
* significant property damage, injury or death ("High Risk Product"). By
* including Cypress's product in a High Risk Product, the manufacturer
* of such system or application assumes all risk of such use and in doing
* so agrees to indemnify Cypress against all liability.
**************************************************mak*****************************/

#include "cyhal.h"
#include "cybsp.h"
#include "cy_retarget_io.h"
#include <float.h>
#include "RTC.h"
#include "Motor_Controll.h"
#include "Detection_Logic.h"
#include "stat.h"
#include "Audio.h"
#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"
#include "Share.h"
#include "queue.h"
#include <stdarg.h>
#include "cyhal_system.h"
#include "app_bt_event_handler.h"
#include "app_bt_bonding.h"
#include "wiced_bt_gatt.h"
#include "wiced_bt_stack.h"
#include "cycfg_bt_settings.h"
#include "cycfg_gatt_db.h"
#include "stat_flash.h"
uint32_t MCU_TIMER = 0;
extern uint64_t cyhal_system_get_boot_time_us(void);

#define USER_BUTTON_PIN P9_3
#define USER_BUTTON_PIN_2 P9_2
cyhal_gpio_callback_data_t cb_data;
cyhal_gpio_callback_data_t cb_data_2;
bool buttonpressed = false;
bool debug_enabled = true;
bool start_auto_sync_flag = false;

cyhal_pdm_pcm_t  pdm_pcm;
Audio_AI_Result_t ai_result = {0};

void Audio_task(void *pvParameters);
void Detection_task(void *pvParameters);
void Motor_task(void *pvParameters);

void Debug_task(void *pvParameters);
void Button_Task(void *pvParameters);

static void init_board(void);
static void halt_error(cy_rslt_t code);
static void BUTTON_SETUP(void);
static void button_handler(void* handler_arg, cyhal_gpio_event_t event);
static void button_handler_2(void* handler_arg, cyhal_gpio_event_t event);

QueueHandle_t xAIQueue;
QueueHandle_t xMotorQueue;
QueueHandle_t xDebugQueue;
QueueHandle_t xButtonQueue;

/*******************************************************************************
* Function Name: main
********************************************************************************
* Summary:
* This is the main function for CM4 CPU. It initializes BSP, PDM micropohone and 
* the ML model. It reads audio data continuously, processes it within the model
* and displays the output.
*
* Parameters:
*  void
*
* Return:
*  int
*

*******************************************************************************/
int main(void)
{
   
 
    /* ── Board & peripheral init ─────────────────────────────────────── */
    init_board();
    
    RTC_Init_Start(0);

    cybt_platform_config_init(&cybsp_bt_platform_cfg);
    
    /* Initialize kvstore BEFORE Bluetooth stack - needed for bonding/keys */
    app_kv_store_init();
    
    stat_flash_load(); 
    
    wiced_bt_stack_init(app_bt_management_callback, &wiced_bt_cfg_settings);

    MOTOR_SETUP();
   
    BUTTON_SETUP();
   
 
    /* ── AI model + microphone init ──────────────────────────────────── */
    IMAI_init();
   
    Audio_Init(&pdm_pcm);
    xAIQueue = xQueueCreate(5, sizeof(evt_ai_result));
    xMotorQueue = xQueueCreate(5, sizeof(evt_motor_trig));
    xDebugQueue = xQueueCreate(10, sizeof(evt_debug_msg));
    xButtonQueue = xQueueCreate(5, sizeof(evt_btn_msg));
    xTaskCreate(Audio_task, "Audio", 8192, NULL, 5, NULL); 
    xTaskCreate(Detection_task, "Detect", 1024, NULL, 4, NULL);
    xTaskCreate(Motor_task, "Motor", 512, NULL, 3, NULL);
    xTaskCreate(Debug_task, "Debug", 512, NULL, 0, NULL);
    xTaskCreate(Button_Task, "Button", 512, NULL, 1, NULL);
    vTaskStartScheduler();
 
    /* ── Main loop ───────────────────────────────────────────────────── */
    for (;;)
    {
      
    }
}




/*******************************************************************************
* Function Name: init_board
********************************************************************************
* Summary:
*    This function is a one-time setup for the board that initializes the device 
*    and board peripherals
*
* Parameters:
*    void
*
* Return:
*    void
*
*
*******************************************************************************/
static void init_board(void)
{
    cy_rslt_t result;
    /* Clear watchdog timer so that it doesn't trigger a reset */
    #if defined (CY_DEVICE_SECURE)
        cyhal_wdt_t wdt_obj;
        result = cyhal_wdt_init(&wdt_obj, cyhal_wdt_get_max_timeout_ms());
        CY_ASSERT(CY_RSLT_SUCCESS == result);
        cyhal_wdt_free(&wdt_obj);
    #endif

    /* Initialize the device and board peripherals */
    result = cybsp_init();
    halt_error(result);

    /* Enable global interrupts */
    __enable_irq();

    /* Initialize retarget-io to use the debug UART port */
    result = cy_retarget_io_init_fc(
        CYBSP_DEBUG_UART_TX,
        CYBSP_DEBUG_UART_RX,
        CYBSP_DEBUG_UART_CTS,
        CYBSP_DEBUG_UART_RTS,
        CY_RETARGET_IO_BAUDRATE);
    halt_error(result);
}




/*******************************************************************************
* Function Name: halt_error
********************************************************************************
* Summary:
*    This function halts the execution using an infinite loop. If the given
*    parameter is 0 (for success) this function does nothing.    
*
* Parameters:
*    code          Return code from the calling function 
*                  
* Return:
*    void
*
*
*******************************************************************************/
static void halt_error(cy_rslt_t code)
{
    if (code != 0)
    {
        for (;;) {}
    }
}


/*******************************************************************************/

void button_handler(void* handler_arg, cyhal_gpio_event_t event) {
    evt_btn_msg msg;
    BaseType_t xHigherPriorityTaskWoken = pdFALSE;
    bool btn2_pressed = (cyhal_gpio_read(USER_BUTTON_PIN_2) == 0);

    if (btn2_pressed) {
        msg.type = EVT_BOTH; // ถ้าเพื่อนโดนกดอยู่ก่อนแล้ว แปลว่ากดพร้อมกัน
    } else {
        msg.type = EVT_BUT1;
    }
    // ส่งเข้า xDebugQueue แทน Semaphore เดิม
    xQueueSendFromISR(xButtonQueue, &msg, &xHigherPriorityTaskWoken);
    portYIELD_FROM_ISR(xHigherPriorityTaskWoken);
    
}

void button_handler_2(void* handler_arg, cyhal_gpio_event_t event) {
    buttonpressed = true;
    evt_btn_msg msg;
    BaseType_t xHigherPriorityTaskWoken = pdFALSE;
    bool btn1_pressed = (cyhal_gpio_read(USER_BUTTON_PIN) == 0);

    if (btn1_pressed) {
        msg.type = EVT_BOTH; 
    } else {
        msg.type = EVT_BUT2;
    }
    // ส่งเข้า xDebugQueue แทน Semaphore เดิม
    xQueueSendFromISR(xButtonQueue, &msg, &xHigherPriorityTaskWoken);
    portYIELD_FROM_ISR(xHigherPriorityTaskWoken);
   
}


void BUTTON_SETUP() {
    // 4. เริ่มต้นขา P5.2 เป็น Input แบบ Pull-up (เพราะปุ่มบนบอร์ดมักต่อลง GND)
    cyhal_gpio_init(USER_BUTTON_PIN, CYHAL_GPIO_DIR_INPUT, CYHAL_GPIO_DRIVE_PULLUP, 1);
    cyhal_gpio_init(USER_BUTTON_PIN_2, CYHAL_GPIO_DIR_INPUT, CYHAL_GPIO_DRIVE_PULLUP, 1);
    
    cb_data.callback = button_handler;
    cb_data_2.callback = button_handler_2;
    cb_data.callback_arg = NULL;
    cb_data_2.callback_arg = NULL;


    // 5. ลงทะเบียนฟังก์ชัน Callback
    cyhal_gpio_register_callback(USER_BUTTON_PIN, &cb_data);
    cyhal_gpio_register_callback(USER_BUTTON_PIN_2, &cb_data_2);

    // 6. เปิดการใช้งาน Interrupt เมื่อมีการกดปุ่ม (Falling Edge)
    cyhal_gpio_enable_event(USER_BUTTON_PIN, CYHAL_GPIO_IRQ_FALL, 3, true);
    cyhal_gpio_enable_event(USER_BUTTON_PIN_2, CYHAL_GPIO_IRQ_FALL, 3, true);
}

//FreeRTOS Task Definitions
void Detection_task(void *pvParameters) {
    evt_ai_result received_box;
    evt_motor_trig motor_box;
    
    for(;;) {
        // --- อยากให้ Task นี้ทำอะไรบ้าง มึงใส่ฟังก์ชันลงไปตรงนี้ได้เลย ---
            if (xQueueReceive(xAIQueue, &received_box, portMAX_DELAY) == pdTRUE) {
            
            uint32_t now = RTC_Get_Unix();
            
            // เรียกใช้ฟังก์ชัน Logic โดยใช้ค่า label ที่ได้จากกล่อง
            if (Snore_sliding(received_box.label, now)) {
            motor_box.trigger = 1;
            xQueueSend(xMotorQueue, &motor_box, 0);  // ส่งเฉพาะตอน trigger
            
            }

            POSTURE_CONFIRMATION(received_box.label, now);
            SNORE_DURA(received_box.label, now);
            
          
        }
        
    }
}

void Audio_task(void *pvParameters) {
    
    evt_ai_result box;
    
    for(;;) {
        // --- อยากให้ Task นี้ทำอะไรบ้าง มึงใส่ฟังก์ชันลงไปตรงนี้ได้เลย ---
            uint32_t now = RTC_Get_Unix();
              /* Read mic → run AI → get result */
             int status = Audio_Process(&pdm_pcm, &ai_result, now);
             if (status == 1) {
            // เชื่อมข้อมูล: เอาผลที่ได้จาก AI ไปใส่ในตัวแปรที่ Logic รอใช้
             strncpy(box.label, ai_result.label_text, sizeof(box.label)); 
             xQueueSend(xAIQueue, &box, 0);
        }
        vTaskDelay(pdMS_TO_TICKS(10)); // พักเครื่องตามสไตล์ FreeRTOS
    }
}

void Motor_task(void *pvParameters) {
    evt_motor_trig received_motor_box;
    
    for(;;) {
        // 1. นอนรอจดหมาย (Blocked)
        if (xQueueReceive(xMotorQueue, &received_motor_box, portMAX_DELAY) == pdTRUE) {
            
            if (received_motor_box.trigger == 1) {
                // 2. เซตว่าเริ่มงาน (เพราะ pulse_finish มันค้างเป็น true จากรอบที่แล้ว)
                pulse_finish = false; 

                // 3. --- ลูปกักตัว: รันจนกว่าจะสั่นครบ SHAKE_ROUND ---
                while (pulse_finish == false) {
                    uint32_t now = RTC_Get_Unix();
                    
                    // เรียกทั้งคู่ซ้ำๆ เพื่อให้ลอจิกเวลาใน Motor_Controll.c ทำงานได้
                    MOTOR_PLUSE(now); 
                    MOTOR_OFF(now);   
                    
                    // พัก 100ms เพื่อให้ Task อื่น (เช่น AI) ได้ทำงานบ้าง และไม่ให้ loop รันเร็วไป
                    vTaskDelay(pdMS_TO_TICKS(100)); 
                }
                
                // 4. พอหลุดลูปแปลว่าสั่นครบแล้ว ค่อยล้างท่อทิ้ง
                xQueueReset(xMotorQueue);
               
            }
        }
    }
}

void Debug_task(void *pvParameters) {
    evt_debug_msg received_msg;
    for(;;) {
        // นอนรอข้อความจากทุก Task
        if (xQueueReceive(xDebugQueue, &received_msg, portMAX_DELAY) == pdTRUE) {
            // พิมพ์ออก Serial Monitor ที่เดียวจบ
            printf("[DEBUG]: %s\n", received_msg.message);
        }
    }
}

// ฟังก์ชันทางลัด เอาไว้เรียกใช้แทน printf เดิมของมึง
void DEBUG_LOG(const char *fmt, ...) {

    if (!debug_enabled) {
        return; 
    }
  
    evt_debug_msg msg;
    va_list args;
    va_start(args, fmt);
    vsnprintf(msg.message, DEBUG_MSG_MAX_LEN, fmt, args);
    va_end(args);
    
    // ส่งลงคิวแบบไม่รอ (Non-blocking) เพื่อไม่ให้ Task หลักเสียเวลา
    xQueueSend(xDebugQueue, &msg, 0); 
}

// รวมร่างเป็น Task เดียว เพื่อจัดการปุ่มทุกประเภท
// รวมร่างเป็น Task เดียว เพื่อจัดการปุ่มทุกประเภท และคอยเช็ก Flag Auto-Sync
void Button_Task(void *pvParameters) {
    evt_btn_msg received_btn;
    
    for(;;) {
        // รอรับค่าปุ่มแค่ 100ms ถ้าไม่มีใครกดก็หลุดไปทำงานบล็อกข้างล่างต่อ
        if (xQueueReceive(xButtonQueue, &received_btn, pdMS_TO_TICKS(100)) == pdTRUE) {
            uint32_t now = RTC_Get_Unix();
            
            // --- ปุ่ม 1: กดเพื่อเทสมอเตอร์ (Manual Motor Test) ---
            if (received_btn.type == EVT_BUT1) {
                static TickType_t last_trigger_time_but1 = 0;
                TickType_t current_time = xTaskGetTickCount();
                
                if ((current_time - last_trigger_time_but1) > pdMS_TO_TICKS(200)) {
                    last_trigger_time_but1 = current_time;
                    snore_haptic_test_buzz();
                   
                }
                
            } 
            // --- ปุ่ม 2: ปรับระดับความแรงมอเตอร์ ---
            else if (received_btn.type == EVT_BUT2) {
                static TickType_t last_trigger_time_but2 = 0;
                TickType_t current_time = xTaskGetTickCount();
                
                if ((current_time - last_trigger_time_but2) > pdMS_TO_TICKS(200)) {
                    last_trigger_time_but2 = current_time;
                    increaseLVL(now, true);
                }
            }
            // --- กดพร้อมกัน 2 ปุ่ม: เปิด/ปิด Debug Mode ---
            else if (received_btn.type == EVT_BOTH) {
                static TickType_t last_trigger_time_both = 0;
                TickType_t current_time = xTaskGetTickCount();
                
                if ((current_time - last_trigger_time_both) > pdMS_TO_TICKS(200)) {
                    last_trigger_time_both = current_time;
                    debug_enabled = !debug_enabled; 
                    printf("\n[SYSTEM]: Debug Mode %s\n", debug_enabled ? "ON" : "OFF");
                }
            }
        } // ปิดบล็อก if รับค่าจากปุ่ม

        // --- ลอจิก Auto-Sync จากแอป Bluetooth ---
        if (start_auto_sync_flag == true) {
            start_auto_sync_flag = false; // เคลียร์สถานะทันที ป้องกันการซิงค์ซ้ำ
            DEBUG_LOG("[SYSTEM]: Auto-Sync Triggered from BLE app!\n");
            Show_Stats_Logs();
            Sync_Logs_To_App(); // ส่งข้อมูลให้แอป
        }
    }
}

void vConfigureTimerForRunTimeStats(void) {
    // SysTick ถูก init โดย FreeRTOS อยู่แล้ว ไม่ต้องทำอะไร
}

uint32_t ulGetRunTimeCounterValue(void) {
    // configTICK_RATE_HZ = 1000 แปลว่า 1 tick = 1ms
    // คูณ 10 เพื่อให้ resolution ละเอียดกว่า task switch
    return xTaskGetTickCount() * 10;
}

void Send_Log_To_App(uint32_t timestamp, uint8_t duration_s, uint8_t haptic_success, uint8_t haptic_flag) 
{
    if (hello_sensor_state.conn_id == 0) {
        return;
    }

    uint8_t packet[7];
    packet[0] = (uint8_t)(timestamp & 0xFF);
    packet[1] = (uint8_t)((timestamp >> 8) & 0xFF);
    packet[2] = (uint8_t)((timestamp >> 16) & 0xFF);
    packet[3] = (uint8_t)((timestamp >> 24) & 0xFF);
    packet[4] = duration_s;
    packet[5] = haptic_success;
    packet[6] = haptic_flag;

    wiced_bt_gatt_server_send_notification(
        hello_sensor_state.conn_id,
        HDLC_LOG_TRANSFER_VALUE,
        sizeof(packet),
        packet,
        NULL
    );
}

