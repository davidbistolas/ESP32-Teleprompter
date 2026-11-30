#include "storage.h"

#include <dirent.h>
#include <stdatomic.h>
#include <string.h>
#include <sys/stat.h>

#include "app_events.h"
#include "driver/sdspi_host.h"
#include "driver/spi_common.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_lv_adapter.h"
#include "esp_timer.h"
#include "sdmmc_cmd.h"
#include "tinyusb.h"
#include "tinyusb_default_config.h"
#include "tinyusb_msc.h"
#include "tusb.h"

/* SD card on SPI2. Chip-select is CH422G EXIO4, held low by board_io, so no CS pin here. */
#define SD_PIN_MOSI 11
#define SD_PIN_SCLK 12
#define SD_PIN_MISO 13

#define SD_MAX_OPEN_FILES 5

static const char *TAG = "storage";

static sdmmc_card_t s_card;
static tinyusb_msc_storage_handle_t s_msc;
static atomic_bool s_available;

/* The card was the computer's when the bus was suspended, so it was taken back for the app. */
static bool s_taken_on_suspend;
static esp_timer_handle_t s_reconnect_timer;

static void msc_event_cb(tinyusb_msc_storage_handle_t handle, tinyusb_msc_event_t *event, void *arg)
{
    (void)handle;
    (void)arg;
    switch (event->id) {
    case TINYUSB_MSC_EVENT_MOUNT_START:
        // About to change owner. The app touches the card only from the LVGL task with
        // the LVGL lock held (see storage.h), so taking the lock waits for any read or
        // write in progress to finish: the filesystem never goes away under an open file.
        esp_lv_adapter_lock(-1);
        atomic_store(&s_available, false);
        esp_lv_adapter_unlock();
        break;
    case TINYUSB_MSC_EVENT_MOUNT_COMPLETE:
        if (event->mount_point == TINYUSB_MSC_STORAGE_MOUNT_APP) {
            ESP_LOGI(TAG, "SD card mounted for the app at %s", STORAGE_MOUNT_POINT);
            atomic_store(&s_available, true);
            app_events_post(APP_EVT_STORAGE_READY);
        } else {
            ESP_LOGI(TAG, "SD card handed to the computer");
            app_events_post(APP_EVT_STORAGE_TO_USB);
        }
        break;
    case TINYUSB_MSC_EVENT_MOUNT_FAILED:
        ESP_LOGE(TAG, "SD card mount/unmount failed (owner %d)", event->mount_point);
        app_events_post(APP_EVT_STORAGE_ERROR);
        break;
    case TINYUSB_MSC_EVENT_FORMAT_REQUIRED:
        ESP_LOGE(TAG, "SD card has no FAT filesystem. Format it as FAT32 on a computer.");
        app_events_post(APP_EVT_STORAGE_ERROR);
        break;
    case TINYUSB_MSC_EVENT_FORMAT_FAILED:
        ESP_LOGE(TAG, "SD card filesystem could not be mounted");
        app_events_post(APP_EVT_STORAGE_ERROR);
        break;
    }
}

static void reconnect_cb(void *arg)
{
    (void)arg;
    ESP_LOGI(TAG, "USB: reconnecting");
    tud_connect();
}

/*
 * Without VBUS sensing (this board has none), unplugging the cable while the board is
 * powered from the other USB port is seen only as a bus suspend. Treat suspend as
 * "computer gone" so the card comes back to the app.
 *
 * On resume (the computer woke up), don't just hand the card back: the app may have
 * changed it meanwhile, and the computer would carry on from its cached copy of the
 * folders and FAT, writing over those changes. Drop off the bus and reconnect instead,
 * so the computer sees the drive removed and inserted, and reads it afresh.
 */
static void usb_event_cb(tinyusb_event_t *event, void *arg)
{
    (void)arg;
    switch (event->id) {
    case TINYUSB_EVENT_ATTACHED:
        ESP_LOGI(TAG, "USB: connected to a computer");
        s_taken_on_suspend = false;
        break;
    case TINYUSB_EVENT_DETACHED:
        ESP_LOGI(TAG, "USB: disconnected");
        break;
    case TINYUSB_EVENT_SUSPENDED:
        ESP_LOGI(TAG, "USB: suspended (unplugged or computer asleep)");
        tinyusb_msc_mount_point_t owner = TINYUSB_MSC_STORAGE_MOUNT_APP;
        if (s_msc && tinyusb_msc_get_storage_mount_point(s_msc, &owner) == ESP_OK
            && owner == TINYUSB_MSC_STORAGE_MOUNT_USB) {
            s_taken_on_suspend = true;
            tinyusb_msc_set_storage_mount_point(s_msc, TINYUSB_MSC_STORAGE_MOUNT_APP);
        }
        break;
    case TINYUSB_EVENT_RESUMED:
        ESP_LOGI(TAG, "USB: resumed");
        if (s_taken_on_suspend) {
            s_taken_on_suspend = false;
            tud_disconnect();
            esp_timer_start_once(s_reconnect_timer, 1000 * 1000);   // long enough for the host to notice
        }
        break;
    default:
        break;
    }
}

static esp_err_t sd_card_init(void)
{
    sdmmc_host_t host = SDSPI_HOST_DEFAULT();

    const spi_bus_config_t bus_cfg = {
        .mosi_io_num = SD_PIN_MOSI,
        .miso_io_num = SD_PIN_MISO,
        .sclk_io_num = SD_PIN_SCLK,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = 4096,
    };
    ESP_RETURN_ON_ERROR(spi_bus_initialize(host.slot, &bus_cfg, SDSPI_DEFAULT_DMA), TAG, "SPI bus init failed");
    ESP_RETURN_ON_ERROR(sdspi_host_init(), TAG, "SDSPI host init failed");

    sdspi_device_config_t dev_cfg = SDSPI_DEVICE_CONFIG_DEFAULT();
    dev_cfg.host_id = host.slot;
    dev_cfg.gpio_cs = GPIO_NUM_NC;

    sdspi_dev_handle_t dev;
    ESP_RETURN_ON_ERROR(sdspi_host_init_device(&dev_cfg, &dev), TAG, "SDSPI device init failed");
    host.slot = dev;

    esp_err_t err = sdmmc_card_init(&host, &s_card);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "No SD card found, or it didn't respond (%s)", esp_err_to_name(err));
        return err;
    }
    sdmmc_card_print_info(stdout, &s_card);
    return ESP_OK;
}

esp_err_t storage_init(bool mount_for_app)
{
    if (sd_card_init() != ESP_OK) {
        app_events_post(APP_EVT_STORAGE_ERROR);
        return ESP_ERR_NOT_FOUND;
    }

    const tinyusb_msc_driver_config_t msc_drv_cfg = {
        .callback = msc_event_cb,
    };
    ESP_RETURN_ON_ERROR(tinyusb_msc_install_driver(&msc_drv_cfg), TAG, "MSC driver install failed");

    const tinyusb_msc_storage_config_t msc_cfg = {
        .medium.card = &s_card,
        .fat_fs = {
            .base_path = STORAGE_MOUNT_POINT,
            .config = {
                .max_files = SD_MAX_OPEN_FILES,
                .format_if_mount_failed = false,
            },
            .do_not_format = true,   // never wipe a card the app can't read
        },
        .mount_point = mount_for_app ? TINYUSB_MSC_STORAGE_MOUNT_APP : TINYUSB_MSC_STORAGE_MOUNT_USB,
    };
    ESP_RETURN_ON_ERROR(tinyusb_msc_new_storage_sdmmc(&msc_cfg, &s_msc), TAG, "MSC storage create failed");

    const esp_timer_create_args_t timer_args = { .callback = reconnect_cb, .name = "usb_reconnect" };
    ESP_RETURN_ON_ERROR(esp_timer_create(&timer_args, &s_reconnect_timer), TAG, "timer create failed");

    const tinyusb_config_t usb_cfg = TINYUSB_DEFAULT_CONFIG(usb_event_cb);
    ESP_RETURN_ON_ERROR(tinyusb_driver_install(&usb_cfg), TAG, "TinyUSB install failed");

    ESP_LOGI(TAG, "USB disk ready");
    return ESP_OK;
}

bool storage_is_available(void)
{
    return atomic_load(&s_available);
}

void storage_log_root(void)
{
    DIR *dir = opendir(STORAGE_MOUNT_POINT);
    if (dir == NULL) {
        ESP_LOGE(TAG, "Can't open %s", STORAGE_MOUNT_POINT);
        return;
    }
    ESP_LOGI(TAG, "Files in %s:", STORAGE_MOUNT_POINT);
    int count = 0;
    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL) {
        ESP_LOGI(TAG, "  %s%s", entry->d_name, entry->d_type == DT_DIR ? "/" : "");
        count++;
    }
    closedir(dir);
    ESP_LOGI(TAG, "(%d entries)", count);
}

/*
 * The name the computer shows for the drive (e.g. Windows' Device Manager shows
 * "<vendor> <product> USB Device"). esp_tinyusb hard-codes "TinyUSB TEST MSC Storage"
 * in tud_msc_inquiry_cb(), but TinyUSB asks this weak callback first and only falls
 * back to that one if this returns 0. The disk's label in Explorer is the card's
 * FAT volume label, set when the card is formatted.
 */
uint32_t tud_msc_inquiry2_cb(uint8_t lun, scsi_inquiry_resp_t *inquiry_resp, uint32_t bufsize)
{
    (void)lun;
    (void)bufsize;
    // SCSI wants these space-padded, not NUL-terminated.
    memset(inquiry_resp->vendor_id, ' ', sizeof(inquiry_resp->vendor_id));
    memset(inquiry_resp->product_id, ' ', sizeof(inquiry_resp->product_id));
    memset(inquiry_resp->product_rev, ' ', sizeof(inquiry_resp->product_rev));
    memcpy(inquiry_resp->vendor_id, "DIY", 3);
    memcpy(inquiry_resp->product_id, "Teleprompter", 12);
    memcpy(inquiry_resp->product_rev, "1.0", 3);
    return sizeof(scsi_inquiry_resp_t);
}
