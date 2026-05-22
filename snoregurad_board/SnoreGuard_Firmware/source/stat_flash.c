/*******************************************************************************
 * File Name: stat_flash.c
 *
 * Description: Flash persistence layer สำหรับ SnoreStats_t
 *              เก็บแยก 2 keys เพื่อให้ขนาดแต่ละ write เล็กกว่า sector size
 *******************************************************************************/

#include "stat_flash.h"
#include "app_bt/app_bt_bonding.h"  /* mtb_kvstore_t, kvstore_obj */
#include "app_flash_common.h"        /* mtb_kvstore_write/read/delete */
#include "cy_retarget_io.h"
#include <string.h>

/* Stats global ถูก define ใน stat.c */
extern SnoreStats_t Stats;

/* Header struct: เก็บ counter + cursor แยกจาก Reports array
 * ขนาด = 4+4+4+4+4 = 20 bytes — เล็กมาก เขียนได้แน่นอน             */
typedef struct {
    uint32_t Total_Shake;
    int      Val_Success;
    int      Val_Fail;
    int      Snore;
    int      cursor;
} stat_header_t;

/*******************************************************************************
 * stat_flash_save
 * เขียน 2 keys:
 *   "stat_hdr"  — counter + cursor (20 bytes)
 *   "stat_rpt"  — Reports array (Max × 20 bytes = 200×20 = 4,000 bytes)
 *******************************************************************************/
void stat_flash_save(void)
{
    cy_rslt_t rslt;

    /* --- Key 1: header (counters + cursor) --- */
    stat_header_t hdr = {
        .Total_Shake = Stats.Total_Shake,
        .Val_Success = Stats.Val_Success,
        .Val_Fail    = Stats.Val_Fail,
        .Snore       = Stats.Snore,
        .cursor      = Stats.cursor,
    };
    printf("[StatFlash] Attempting to write %lu bytes for reports\r\n",
       (uint32_t)Max * sizeof(SnoreReport_t));
    printf("[StatFlash] sizeof SnoreReport_t = %u\r\n", sizeof(SnoreReport_t));
    rslt = mtb_kvstore_write(&kvstore_obj,
                             KV_KEY_STAT_HDR,
                             (const uint8_t *)&hdr,
                             sizeof(stat_header_t));
    if (CY_RSLT_SUCCESS != rslt)
    {
        printf("[StatFlash] ERROR: save header failed (%lu)\r\n",
               (unsigned long)rslt);
        return;
    }

    /* --- Key 2: Reports array (เฉพาะ Max entries ที่ใช้จริง) --- */
    rslt = mtb_kvstore_write(&kvstore_obj,
                             KV_KEY_STAT_RPT,
                             (const uint8_t *)Stats.Reports,
                             (uint32_t)Max * sizeof(SnoreReport_t));
    if (CY_RSLT_SUCCESS != rslt)
    {
        printf("[StatFlash] ERROR: save reports failed (%lu)\r\n",
               (unsigned long)rslt);
        return;
    }

#ifdef SNOREGUARD_DEBUG_LOG
    printf("[StatFlash] Saved to flash (cursor=%d).\r\n", Stats.cursor);
#endif
}

/*******************************************************************************
 * stat_flash_load
 *******************************************************************************/
void stat_flash_load(void)
{
    cy_rslt_t rslt;
    uint32_t  read_len;

    /* --- โหลด header --- */
    stat_header_t hdr = {0};
    read_len = sizeof(stat_header_t);
    rslt = mtb_kvstore_read(&kvstore_obj,
                            KV_KEY_STAT_HDR,
                            (uint8_t *)&hdr,
                            &read_len);
    if (CY_RSLT_SUCCESS != rslt)
    {
        memset(&Stats, 0, sizeof(SnoreStats_t));
#ifdef SNOREGUARD_DEBUG_LOG
        printf("[StatFlash] No valid Stats in flash – starting fresh.\r\n");
#endif
        return;
    }

    /* Sanity check cursor */
    if (hdr.cursor < 0 || hdr.cursor > Max)
    {
        printf("[StatFlash] WARN: cursor out of range (%d) – resetting.\r\n",
               hdr.cursor);
        memset(&Stats, 0, sizeof(SnoreStats_t));
        return;
    }

    /* --- โหลด Reports array --- */
    read_len = (uint32_t)Max * sizeof(SnoreReport_t);
    rslt = mtb_kvstore_read(&kvstore_obj,
                            KV_KEY_STAT_RPT,
                            (uint8_t *)Stats.Reports,
                            &read_len);
    if (CY_RSLT_SUCCESS != rslt)
    {
        memset(&Stats, 0, sizeof(SnoreStats_t));
        printf("[StatFlash] ERROR: load reports failed – resetting.\r\n");
        return;
    }

    /* คืนค่า counters + cursor */
    Stats.Total_Shake = hdr.Total_Shake;
    Stats.Val_Success = hdr.Val_Success;
    Stats.Val_Fail    = hdr.Val_Fail;
    Stats.Snore       = hdr.Snore;
    Stats.cursor      = hdr.cursor;

    printf("[StatFlash] Restored Stats from flash: cursor=%d\r\n",
           Stats.cursor);
}

/*******************************************************************************
 * stat_flash_clear
 *******************************************************************************/
void stat_flash_clear(void)
{
    mtb_kvstore_delete(&kvstore_obj, KV_KEY_STAT_HDR);
    mtb_kvstore_delete(&kvstore_obj, KV_KEY_STAT_RPT);
    printf("[StatFlash] Flash cleared.\r\n");
}