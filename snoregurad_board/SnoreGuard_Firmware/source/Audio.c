#include "Audio.h"
#include "Detection_Logic.h"  /* Detection_is_audio_suppressed() */
#include "cy_retarget_io.h"
#include "RTC.h"
#include "Share.h"
#include <FreeRTOS.h>
#include <task.h>


 char *label_text[] = IMAI_DATA_OUT_SYMBOLS;
 int16_t prev_best_label = 0;


 void pdm_frequency_fix(void);
 static void halt_audio_error(cy_rslt_t result);






 void Audio_Init(cyhal_pdm_pcm_t* pdm_pcm){
     cy_rslt_t result;
    cyhal_clock_t audio_clock;
    cyhal_clock_t pll_clock;

    const cyhal_pdm_pcm_cfg_t pdm_pcm_cfg =
    {
        .sample_rate     = SAMPLE_RATE_HZ,              /* Sample rate in Hz */
        .decimation_rate = DECIMATION_RATE,             /* Decimation Rate of the PDM/PCM block */
        .mode            = CYHAL_PDM_PCM_MODE_LEFT,     /* Microphone to use (Channel) */
        .word_length     = AUIDO_BITS_PER_SAMPLE,       /* Bits per sample */
        .left_gain       = MICROPHONE_GAIN,             /* Left channel gain dB ("volume") */
        .right_gain      = MICROPHONE_GAIN,             /* Right channel gain dB ("volume") */
    };

    /* Initialize the PLL */
    result = cyhal_clock_reserve(&pll_clock, &CYHAL_CLOCK_PLL[1]);
    halt_audio_error(result);
    result = cyhal_clock_set_frequency(&pll_clock, AUDIO_SYS_CLOCK_HZ, NULL);
    halt_audio_error(result);
    result = cyhal_clock_set_enabled(&pll_clock, true, true);
    halt_audio_error(result);

    /* Initialize the audio subsystem clock (CLK_HF[1])
     * The CLK_HF[1] is the root clock for the I2S and PDM/PCM blocks */
    result = cyhal_clock_reserve(&audio_clock, &CYHAL_CLOCK_HF[1]);
    halt_audio_error(result);

    /* Source the audio subsystem clock from PLL */
    result = cyhal_clock_set_source(&audio_clock, &pll_clock);
    halt_audio_error(result);
    result = cyhal_clock_set_enabled(&audio_clock, true, true);
    halt_audio_error(result);

    /* Initialize the pulse-density modulation to pulse-code modulation (PDM/PCM) converter. */
    result = cyhal_pdm_pcm_init(pdm_pcm, PDM_DATA, PDM_CLK, &audio_clock, &pdm_pcm_cfg);
    halt_audio_error(result);

    /* Clear PDM/PCM RX FIFO */
    result = cyhal_pdm_pcm_clear(pdm_pcm);
    halt_audio_error(result);

    /* Workaround to fix PDM clock, see comment above. */
    pdm_frequency_fix();

    /* Start PDM/PCM */
    result = cyhal_pdm_pcm_start(pdm_pcm);
    halt_audio_error(result);
 }


 int Audio_Process(cyhal_pdm_pcm_t* pdm_pcm, Audio_AI_Result_t* out, uint32_t unix_time){

    static int16_t  audio_buffer[AUDIO_BUFFER_SIZE];
    float           label_scores[IMAI_DATA_OUT_COUNT];
    cy_rslt_t       result;
    size_t          audio_count = AUDIO_BUFFER_SIZE;
    float           sample, sample_abs;
    float           sample_max      = 0.0f;
    static float    sample_max_slow = 0.0f;
    int16_t         best_label      = 0;
    float           max_score       = -1000.0f;
 
    /* ── 1. Read audio from microphone ─────────────────────────────────── */
    memset(audio_buffer, 0, sizeof(audio_buffer));
    size_t total_count = 0;
    while (total_count < AUDIO_BUFFER_SIZE)
    {
    size_t chunk = AUDIO_BUFFER_SIZE - total_count;
    result = cyhal_pdm_pcm_read(pdm_pcm,
                                (void*)(audio_buffer + total_count),
                                &chunk);
    halt_audio_error(result);
    if (chunk == 0) break;
    total_count += chunk;
    }
    audio_count = total_count;
    /* ── 2. Normalize + feed samples into IMAI model ────────────────────── */
    sample_max_slow -= 0.0005f;
    sample_max       = 0.0f;
 
     for (int i = 0; i < (int)audio_count; i++)
    {
        sample = SAMPLE_NORMALIZE(audio_buffer[i]) * DIGITAL_BOOST_FACTOR;
        if      (sample >  1.0f) sample =  1.0f;
        else if (sample < -1.0f) sample = -1.0f;

        result = IMAI_enqueue(&sample);
        halt_audio_error(result);

        sample_abs = fabsf(sample);
        if (sample_abs > sample_max)      sample_max      = sample_abs;
        if (sample_max > sample_max_slow) sample_max_slow = sample_max;

        // ── dequeue อยู่ใน loop ──
        best_label = 0;
        max_score  = -1000.0f;

        switch(IMAI_dequeue(label_scores))
        {
            case IMAI_RET_SUCCESS:
                for(int j = 0; j < IMAI_DATA_OUT_COUNT; j++)
                {
                    if (label_scores[j] > max_score)
                    {
                        max_score  = label_scores[j];
                        best_label = j;
                    }
                }
                DEBUG_LOG("\r\n");

                if(prev_best_label != 0 && label_scores[prev_best_label] > 0.35)
                {
                    best_label = prev_best_label;
                    DEBUG_LOG("Output: %s%lu\r\n", label_text[best_label], unix_time);
                }
                else if(best_label != 0 && max_score >= 0.5)
                {
                    prev_best_label = best_label;
                    DEBUG_LOG("Output: %s%lu\r\n", label_text[best_label], unix_time);
                }
                else
                {
                    best_label      = 0;
                    prev_best_label = 0;
                }

                /* Post-haptic mic-suppression window: motor vibration couples
                 * back into the PDM mic. Force "silent" (label 0) during the
                 * suppression window so posture validation isn't triggered
                 * by the device's own shake. */
                {
                    uint32_t now_up =
                        (uint32_t)(xTaskGetTickCount() / configTICK_RATE_HZ);
                    if (Detection_is_audio_suppressed(now_up)) {
                        best_label      = 0;
                        prev_best_label = 0;
                    }
                }

                out->best_label = best_label;
                out->max_score  = max_score;
                out->label_text = label_text[best_label];
                return 1;

            case IMAI_RET_NODATA:
                break;  // ← วน loop ต่อ ไม่ return!

            default:
                return -1;
        }
    }
    return 0;  // ← loop จบแล้วยังไม่มี SUCCESS
}



void pdm_frequency_fix(void)
{
    static uint32_t* pdm_reg = (uint32_t*)(0x40A00010);
    uint32_t clk_div1   = 2;
    uint32_t clk_div2   = 1;
    uint32_t clk_div3   = 8;
    uint32_t sinc_rate  = AUDIO_SYS_CLOCK_HZ / (clk_div1 * clk_div2 * clk_div3 * 2 * SAMPLE_RATE_HZ);
    uint32_t pdm_data   = ((clk_div1 - 1) << 0)
                        | ((clk_div2 - 1) << 4)
                        | ((clk_div3 - 1) << 8)
                        | (sinc_rate      << 16);
    *pdm_reg = pdm_data;
}
 
static void halt_audio_error(cy_rslt_t result)
{
    if (result != CY_RSLT_SUCCESS)
    {
        for (;;) {} /* Halt on error */
    }
}

