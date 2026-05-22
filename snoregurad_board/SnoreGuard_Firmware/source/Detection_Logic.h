#include<stdint.h>
#include <stdbool.h>
#include "Motor_Controll.h"

#ifndef DERECTION_LOGIC_H
#define DERECTION_LOGIC_H

/* Episode-merging guards ported from the previous snore_detect.c implementation.
 * SNORE_DURA() now treats successive snore frames as one episode and only
 * logs after SNORE_EPISODE_GAP_S seconds of silence, clamped to the
 * uint8_t-safe range. */
#define SNORE_EPISODE_GAP_S    15u   /* seconds of silence to close an episode */
#define SNORE_EPISODE_MIN_DUR_S 3u   /* drop episodes shorter than this  */
#define SNORE_EPISODE_MAX_DUR_S 240u /* duration_s is uint8_t (max 255)  */

bool Snore_sliding(const char* label,uint32_t MCU_TIMER);
void POSTURE_CONFIRMATION(const char* label , uint32_t MCU_TIMER);
void SNORE_DURA(const char* label , uint32_t MCU_TIMER);

/* Post-haptic audio-suppression window. Detection_task asks Audio_task to
 * ignore any frames captured before this uptime (seconds), to avoid the
 * motor's own vibration coupling back into the mic as a false snore. */
void Detection_suppress_audio_until(uint32_t until_uptime_s);
bool Detection_is_audio_suppressed(uint32_t now_uptime_s);

#endif