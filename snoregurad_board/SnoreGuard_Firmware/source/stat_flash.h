/*******************************************************************************
 * File Name: stat_flash.h
 *******************************************************************************/

#ifndef STAT_FLASH_H
#define STAT_FLASH_H

#include "stat.h"
#include <stdint.h>

/* KV-store keys */
#define KV_KEY_STAT_HDR   "stat_hdr"   /* counters + cursor (20 bytes)        */
#define KV_KEY_STAT_RPT   "stat_rpt"   /* Reports array (Max × 20 bytes)      */

void stat_flash_load(void);
void stat_flash_save(void);
void stat_flash_clear(void);

#endif /* STAT_FLASH_H */