#include "app_events.h"

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "lvgl.h"

#define APP_EVENT_QUEUE_LEN  16
#define APP_EVENT_POLL_MS    20

static const char *TAG = "app_events";
static QueueHandle_t s_queue;
static app_event_handler_t s_handler;

static void drain_timer_cb(lv_timer_t *timer)
{
    (void)timer;
    app_event_t ev;
    while (xQueueReceive(s_queue, &ev, 0) == pdTRUE) {
        if (s_handler) {
            s_handler(&ev);
        }
    }
}

void app_events_init(app_event_handler_t handler)
{
    if (s_queue == NULL) {
        s_queue = xQueueCreate(APP_EVENT_QUEUE_LEN, sizeof(app_event_t));
    }
    s_handler = handler;
    lv_timer_create(drain_timer_cb, APP_EVENT_POLL_MS, NULL);
}

bool app_events_post(app_event_type_t type)
{
    return app_events_post_arg(type, 0);
}

bool app_events_post_arg(app_event_type_t type, int arg)
{
    if (s_queue == NULL) {
        ESP_LOGW(TAG, "event %d dropped: queue not created", type);
        return false;
    }
    app_event_t ev = { .type = type, .arg = arg };
    if (xQueueSend(s_queue, &ev, 0) != pdTRUE) {
        ESP_LOGW(TAG, "event %d dropped: queue full", type);
        return false;
    }
    return true;
}
