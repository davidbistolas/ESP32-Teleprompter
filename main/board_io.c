#include "board_io.h"

#include "driver/i2c.h"
#include "esp_log.h"
#include "waveshare_rgb_lcd_port.h"

#define CH422G_ADDR_MODE    0x24
#define CH422G_ADDR_OUTPUT  0x38
#define CH422G_MODE_OUTPUT  0x01

#define EXIO_TOUCH_RST  (1u << 1)
#define EXIO_BACKLIGHT  (1u << 2)
#define EXIO_LCD_PWR    (1u << 3)
#define EXIO_SD_CS      (1u << 4)
#define EXIO_USB_SEL    (1u << 5)

static const char *TAG = "board_io";

esp_err_t board_io_init(void)
{
    /* Touch running, backlight on, LCD powered, SD selected (CS low), USB selected (low). */
    uint8_t out = EXIO_TOUCH_RST | EXIO_BACKLIGHT | EXIO_LCD_PWR;
    const TickType_t timeout = pdMS_TO_TICKS(I2C_MASTER_TIMEOUT_MS);

    uint8_t mode = CH422G_MODE_OUTPUT;
    esp_err_t err = i2c_master_write_to_device(I2C_MASTER_NUM, CH422G_ADDR_MODE, &mode, 1, timeout);
    if (err == ESP_OK) {
        err = i2c_master_write_to_device(I2C_MASTER_NUM, CH422G_ADDR_OUTPUT, &out, 1, timeout);
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "CH422G write failed: %s", esp_err_to_name(err));
    } else {
        ESP_LOGI(TAG, "CH422G outputs 0x%02X (SD CS low, USB selected)", out);
    }
    return err;
}
