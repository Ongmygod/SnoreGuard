/*******************************************************************************
 * File Name: main.c
 *
 * Description: SnoreGuard firmware entry point.
 *
 * Architecture (queue-based, ported from D:\ACADEMIC\snoreguard_project\code):
 *
 *   FreeRTOS task graph:
 *     Audio_task      --> xAIQueue      --> Detection_task
 *                                            |
 *                                            +-> xMotorQueue --> Motor_task
 *                                            +-> SNORE_DURA -> stat.c Logging()
 *
 *     Button_Task     <-- xButtonQueue  <-- ISR (P9_3, P9_2)
 *                     +-> auto-sync poll (start_auto_sync_flag from BLE CCCD)
 *
 *     Debug_task      <-- xDebugQueue   <-- DEBUG_LOG() from anywhere
 *
 *   BLE lifecycle:
 *     - Advertising as "SnoreGuard"
 *     - Phone writes Time Sync          -> RTC_Sync_And_Rebase()
 *     - Phone subscribes to Log Transfer (CCCD = 0x0001)
 *           -> start_auto_sync_flag = true   (no button press required)
 *     - Button_Task picks up the flag and runs Sync_Logs_To_App()
 *     - Phone writes 0x01 to Sync Ack   -> memset(Stats) + stat_flash_clear()
 *
 *   Timestamp fallback:
 *     - At boot, RTC is seeded with the fallback base so pre-sync logs carry
 *       a recognisable ~Nov 2023 timestamp the app flags as fallback.
 *     - When phone writes Time Sync, RTC_Sync_And_Rebase() updates the RTC
 *       AND walks Stats.Reports[] to add the offset, so historical logs are
 *       backfilled with real calendar time.
 *******************************************************************************/

#include "cyhal.h"
#include "cybsp.h"
#include "cy_retarget_io.h"
#include <float.h>
#include <stdarg.h>
#include <string.h>

#include "RTC.h"
#include "Motor_Controll.h"
#include "Detection_Logic.h"
#include "stat.h"
#include "stat_flash.h"
#include "Audio.h"
#include "Share.h"

#include <FreeRTOS.h>
#include <task.h>
#include <semphr.h>
#include <queue.h>

#include "cyhal_system.h"
#include "app_bt_event_handler.h"
#include "app_bt_bonding.h"
#include "app_flash_common.h"
#include "wiced_bt_gatt.h"
#include "wiced_bt_stack.h"
#include "cybsp_bt_config.h"
#include "cybt_platform_config.h"
#include "cycfg_bt_settings.h"
#include "cycfg_gatt_db.h"

#ifdef ENABLE_BT_SPY_LOG
#include "cybt_debug_uart.h"
#endif

/* Pin assignments (match D:\ACADEMIC\snoreguard_project\code main.c) */
#define USER_BUTTON_PIN     P9_3
#define USER_BUTTON_PIN_2   P9_2

/* Task stack sizes (FreeRTOS words = 4 bytes on Cortex-M4).
 * Raised over friend's defaults to absorb the depth of app_bt_*  /
 * wiced_bt_*  calls reached via Sync_Logs_To_App() and increaseLVL(). */
#define AUDIO_TASK_STACK        8192u
#define DETECTION_TASK_STACK    2048u   /* was 1024 */
#define MOTOR_TASK_STACK         512u
#define DEBUG_TASK_STACK         512u
#define BUTTON_TASK_STACK       2048u   /* was 512 */

#define AUDIO_TASK_PRIORITY      5u
#define DETECTION_TASK_PRIORITY  4u
#define MOTOR_TASK_PRIORITY      3u
#define DEBUG_TASK_PRIORITY      0u
#define BUTTON_TASK_PRIORITY     1u

/* Globals */
cyhal_gpio_callback_data_t cb_data;
cyhal_gpio_callback_data_t cb_data_2;

bool buttonpressed         = false;
bool debug_enabled         = true;
bool start_auto_sync_flag  = false;

cyhal_pdm_pcm_t   pdm_pcm;
Audio_AI_Result_t ai_result = {0};

QueueHandle_t xAIQueue;
QueueHandle_t xMotorQueue;
QueueHandle_t xDebugQueue;
QueueHandle_t xButtonQueue;

/* Forward declarations */
static void Audio_task(void *pvParameters);
static void Detection_task(void *pvParameters);
static void Motor_task(void *pvParameters);
static void Debug_task(void *pvParameters);
static void Button_Task(void *pvParameters);

static void init_board(void);
static void halt_error(cy_rslt_t code);
static void BUTTON_SETUP(void);
static void button_handler(void* handler_arg, cyhal_gpio_event_t event);
static void button_handler_2(void* handler_arg, cyhal_gpio_event_t event);

/* Defined in app_bt_gatt_handler.c; called from Sync_Logs_To_App() in stat.c. */
extern void Send_Log_To_App(uint32_t timestamp, uint8_t duration_s,
                            uint8_t haptic_success, uint8_t haptic_flag);

/*******************************************************************************
 * main
 *******************************************************************************/
int main(void)
{
    init_board();

    printf("\r\n");
    printf("============================================================\r\n");
    printf("  SnoreGuard Firmware - Queue-based architecture            \r\n");
    printf("  PSoC6 CY8CKIT-062S2-AI                                    \r\n");
    printf("============================================================\r\n");

    /* Seed RTC with fallback base so pre-sync logs carry a recognisable
     * ~Nov 2023 timestamp the app flags as fallback. */
    RTC_Init_Start(0);

    cybt_platform_config_init(&cybsp_bt_platform_cfg);

    /* kvstore must come up before BT (BT stack stores link keys there). */
    app_kv_store_init();

    /* Restore counters + Reports[] from flash if a prior session wrote them. */
    stat_flash_load();

    if (WICED_BT_SUCCESS != wiced_bt_stack_init(app_bt_management_callback,
                                                &wiced_bt_cfg_settings))
    {
        printf("ERROR: BT stack init failed\r\n");
        CY_ASSERT(0);
    }

    MOTOR_SETUP();
    BUTTON_SETUP();

    IMAI_init();
    Audio_Init(&pdm_pcm);

    xAIQueue     = xQueueCreate(5,  sizeof(evt_ai_result));
    xMotorQueue  = xQueueCreate(5,  sizeof(evt_motor_trig));
    xDebugQueue  = xQueueCreate(10, sizeof(evt_debug_msg));
    xButtonQueue = xQueueCreate(5,  sizeof(evt_btn_msg));

    xTaskCreate(Audio_task,     "Audio",  AUDIO_TASK_STACK,
                NULL, AUDIO_TASK_PRIORITY,     NULL);
    xTaskCreate(Detection_task, "Detect", DETECTION_TASK_STACK,
                NULL, DETECTION_TASK_PRIORITY, NULL);
    xTaskCreate(Motor_task,     "Motor",  MOTOR_TASK_STACK,
                NULL, MOTOR_TASK_PRIORITY,     NULL);
    xTaskCreate(Debug_task,     "Debug",  DEBUG_TASK_STACK,
                NULL, DEBUG_TASK_PRIORITY,     NULL);
    xTaskCreate(Button_Task,    "Button", BUTTON_TASK_STACK,
                NULL, BUTTON_TASK_PRIORITY,    NULL);

    vTaskStartScheduler();

    for (;;) { }
}

/* configCHECK_FOR_STACK_OVERFLOW = 2 in FreeRTOSConfig.h */
void vApplicationStackOverflowHook(TaskHandle_t xTask, char *pcTaskName)
{
    (void)xTask;
    taskDISABLE_INTERRUPTS();
    printf("\r\n!!! STACK OVERFLOW in task: %s !!!\r\n", pcTaskName);
    CY_ASSERT(0);
}

static void init_board(void)
{
    cy_rslt_t result;

#if defined (CY_DEVICE_SECURE)
    {
        cyhal_wdt_t wdt_obj;
        result = cyhal_wdt_init(&wdt_obj, cyhal_wdt_get_max_timeout_ms());
        CY_ASSERT(CY_RSLT_SUCCESS == result);
        cyhal_wdt_free(&wdt_obj);
    }
#endif

    result = cybsp_init();
    halt_error(result);

    __enable_irq();

    result = cy_retarget_io_init_fc(CYBSP_DEBUG_UART_TX,
                                    CYBSP_DEBUG_UART_RX,
                                    CYBSP_DEBUG_UART_CTS,
                                    CYBSP_DEBUG_UART_RTS,
                                    CY_RETARGET_IO_BAUDRATE);
    halt_error(result);
}

static void halt_error(cy_rslt_t code)
{
    if (code != 0) { for (;;) {} }
}

static void BUTTON_SETUP(void)
{
    cyhal_gpio_init(USER_BUTTON_PIN,   CYHAL_GPIO_DIR_INPUT, CYHAL_GPIO_DRIVE_PULLUP, 1);
    cyhal_gpio_init(USER_BUTTON_PIN_2, CYHAL_GPIO_DIR_INPUT, CYHAL_GPIO_DRIVE_PULLUP, 1);

    cb_data.callback     = button_handler;
    cb_data_2.callback   = button_handler_2;
    cb_data.callback_arg   = NULL;
    cb_data_2.callback_arg = NULL;

    cyhal_gpio_register_callback(USER_BUTTON_PIN,   &cb_data);
    cyhal_gpio_register_callback(USER_BUTTON_PIN_2, &cb_data_2);

    cyhal_gpio_enable_event(USER_BUTTON_PIN,   CYHAL_GPIO_IRQ_FALL, 3, true);
    cyhal_gpio_enable_event(USER_BUTTON_PIN_2, CYHAL_GPIO_IRQ_FALL, 3, true);
}

static void button_handler(void* handler_arg, cyhal_gpio_event_t event)
{
    (void)handler_arg; (void)event;
    evt_btn_msg msg;
    BaseType_t xHigherPriorityTaskWoken = pdFALSE;
    bool btn2_pressed = (cyhal_gpio_read(USER_BUTTON_PIN_2) == 0);

    msg.type = btn2_pressed ? EVT_BOTH : EVT_BUT1;
    xQueueSendFromISR(xButtonQueue, &msg, &xHigherPriorityTaskWoken);
    portYIELD_FROM_ISR(xHigherPriorityTaskWoken);
}

static void button_handler_2(void* handler_arg, cyhal_gpio_event_t event)
{
    (void)handler_arg; (void)event;
    buttonpressed = true;
    evt_btn_msg msg;
    BaseType_t xHigherPriorityTaskWoken = pdFALSE;
    bool btn1_pressed = (cyhal_gpio_read(USER_BUTTON_PIN) == 0);

    msg.type = btn1_pressed ? EVT_BOTH : EVT_BUT2;
    xQueueSendFromISR(xButtonQueue, &msg, &xHigherPriorityTaskWoken);
    portYIELD_FROM_ISR(xHigherPriorityTaskWoken);
}

static void Audio_task(void *pvParameters)
{
    (void)pvParameters;
    evt_ai_result box;

    for (;;)
    {
        uint32_t now = RTC_Get_Unix();
        int status = Audio_Process(&pdm_pcm, &ai_result, now);
        if (status == 1)
        {
            strncpy(box.label, ai_result.label_text, sizeof(box.label) - 1);
            box.label[sizeof(box.label) - 1] = '\0';
            (void)xQueueSend(xAIQueue, &box, 0);
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

static void Detection_task(void *pvParameters)
{
    (void)pvParameters;
    evt_ai_result   received_box;
    evt_motor_trig  motor_box;

    for (;;)
    {
        if (xQueueReceive(xAIQueue, &received_box, portMAX_DELAY) == pdTRUE)
        {
            uint32_t now = RTC_Get_Unix();

            if (Snore_sliding(received_box.label, now))
            {
                motor_box.trigger = 1;
                (void)xQueueSend(xMotorQueue, &motor_box, 0);
            }

            POSTURE_CONFIRMATION(received_box.label, now);
            SNORE_DURA(received_box.label, now);
        }
    }
}

static void Motor_task(void *pvParameters)
{
    (void)pvParameters;
    evt_motor_trig received_motor_box;

    for (;;)
    {
        if (xQueueReceive(xMotorQueue, &received_motor_box, portMAX_DELAY) == pdTRUE)
        {
            if (received_motor_box.trigger == 1)
            {
                pulse_finish = false;
                while (pulse_finish == false)
                {
                    uint32_t now = RTC_Get_Unix();
                    MOTOR_PLUSE(now);
                    MOTOR_OFF(now);
                    vTaskDelay(pdMS_TO_TICKS(100));
                }
                xQueueReset(xMotorQueue);
            }
        }
    }
}

static void Debug_task(void *pvParameters)
{
    (void)pvParameters;
    evt_debug_msg received_msg;
    for (;;)
    {
        if (xQueueReceive(xDebugQueue, &received_msg, portMAX_DELAY) == pdTRUE)
        {
            printf("[DEBUG]: %s\n", received_msg.message);
        }
    }
}

void DEBUG_LOG(const char *fmt, ...)
{
    if (!debug_enabled) return;

    evt_debug_msg msg;
    va_list args;
    va_start(args, fmt);
    vsnprintf(msg.message, DEBUG_MSG_MAX_LEN, fmt, args);
    va_end(args);

    (void)xQueueSend(xDebugQueue, &msg, 0);
}

/* Sync is triggered by the phone subscribing to Log Transfer. The GATT write
 * handler sets start_auto_sync_flag = true and this task picks it up.
 * Button presses are kept for manual test: BUT1 = test buzz, BUT2 = cycle
 * haptic level, BOTH = toggle debug. */
static void Button_Task(void *pvParameters)
{
    (void)pvParameters;
    evt_btn_msg received_btn;

    for (;;)
    {
        if (xQueueReceive(xButtonQueue, &received_btn, pdMS_TO_TICKS(100)) == pdTRUE)
        {
            uint32_t now = RTC_Get_Unix();

            if (received_btn.type == EVT_BUT1)
            {
                static TickType_t last_trigger_but1 = 0;
                TickType_t current_time = xTaskGetTickCount();
                if ((current_time - last_trigger_but1) > pdMS_TO_TICKS(200))
                {
                    last_trigger_but1 = current_time;
                    snore_haptic_test_buzz();
                }
            }
            else if (received_btn.type == EVT_BUT2)
            {
                static TickType_t last_trigger_but2 = 0;
                TickType_t current_time = xTaskGetTickCount();
                if ((current_time - last_trigger_but2) > pdMS_TO_TICKS(200))
                {
                    last_trigger_but2 = current_time;
                    increaseLVL(now, true);
                }
            }
            else if (received_btn.type == EVT_BOTH)
            {
                static TickType_t last_trigger_both = 0;
                TickType_t current_time = xTaskGetTickCount();
                if ((current_time - last_trigger_both) > pdMS_TO_TICKS(200))
                {
                    last_trigger_both = current_time;
                    debug_enabled = !debug_enabled;
                    printf("\n[SYSTEM]: Debug Mode %s\n", debug_enabled ? "ON" : "OFF");
                }
            }
        }

        if (start_auto_sync_flag == true)
        {
            start_auto_sync_flag = false;
            DEBUG_LOG("[SYSTEM]: Auto-Sync Triggered from BLE app!\n");
            Show_Stats_Logs();
            Sync_Logs_To_App();
        }
    }
}

/* configGENERATE_RUN_TIME_STATS = 1 hooks */
void vConfigureTimerForRunTimeStats(void) { /* SysTick is FreeRTOS-managed */ }
uint32_t ulGetRunTimeCounterValue(void)    { return xTaskGetTickCount() * 10u; }
