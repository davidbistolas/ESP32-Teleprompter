#include "boot_guard.h"

#include <stdint.h>

#include "esp_attr.h"
#include "esp_log.h"
#include "esp_system.h"

static const char *TAG = "boot_guard";

#define MAGIC 0x7E1E9A0Du

RTC_NOINIT_ATTR static uint32_t s_magic;
RTC_NOINIT_ATTR static uint32_t s_failed_loads;   // loads started but not finished, in a row

static bool s_safe_mode;
static bool s_loading;

void boot_guard_init(void)
{
    esp_reset_reason_t reason = esp_reset_reason();
    bool crashed = reason == ESP_RST_PANIC || reason == ESP_RST_INT_WDT || reason == ESP_RST_TASK_WDT
                   || reason == ESP_RST_WDT || reason == ESP_RST_BROWNOUT;
    if (s_magic != MAGIC || !crashed) {
        s_magic = MAGIC;
        s_failed_loads = 0;
    }
    s_safe_mode = s_failed_loads >= BOOT_GUARD_MAX_FAILED_LOADS;
    if (s_safe_mode) {
        ESP_LOGE(TAG, "Crashed while loading the SD card %u times in a row: safe mode, card not loaded",
                 (unsigned)s_failed_loads);
    } else if (s_failed_loads > 0) {
        ESP_LOGW(TAG, "Crashed while loading the SD card last time (%u)", (unsigned)s_failed_loads);
    }
}

bool boot_guard_safe_mode(void)
{
    return s_safe_mode;
}

void boot_guard_load_start(void)
{
    if (!s_loading) {
        s_loading = true;
        s_failed_loads++;
    }
}

void boot_guard_load_done(void)
{
    s_loading = false;
    s_failed_loads = 0;
}
