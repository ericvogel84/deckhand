/* T-006: ESP32-S3-USB-OTG board pins for the USB-A host port. */
#include "board_otg.h"

#include "driver/gpio.h"
#include "esp_log.h"

/* Espressif ESP32-S3-USB-OTG user guide: power/USB-switch pins. */
#define BOARD_PIN_BOOST_EN       GPIO_NUM_13   /* battery boost enable (must stay low) */
#define BOARD_PIN_DEV_VBUS_EN    GPIO_NUM_12   /* power the host port from USB_DEV */
#define BOARD_PIN_LIMIT_EN       GPIO_NUM_17   /* enable the 500 mA current limiter */
#define BOARD_PIN_USB_SEL        GPIO_NUM_18   /* route ESP32 USB D+/D- to the host port */
#define BOARD_PIN_OVER_CURRENT   GPIO_NUM_21   /* input, high = over-current */

static const char *TAG = "board_otg";

static esp_err_t drive_output(gpio_num_t pin, uint32_t level)
{
    gpio_config_t config = {
        .pin_bit_mask = BIT64(pin),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    /* Set the level while the pin is still an input, so switching to output cannot glitch. */
    esp_err_t err = gpio_set_level(pin, level);

    if (err == ESP_OK) {
        err = gpio_config(&config);
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "GPIO%d -> %u failed: %s", pin, (unsigned)level,
                 esp_err_to_name(err));
    }
    return err;
}

esp_err_t board_otg_usb_host_power_on(void)
{
    gpio_config_t over_current = {
        .pin_bit_mask = BIT64(BOARD_PIN_OVER_CURRENT),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    esp_err_t err;

    /* Order matters: never have DEV_VBUS_EN and BOOST_EN high at the same time. */
    err = drive_output(BOARD_PIN_BOOST_EN, 0);
    if (err != ESP_OK) {
        return err;
    }
    err = drive_output(BOARD_PIN_DEV_VBUS_EN, 1);
    if (err != ESP_OK) {
        return err;
    }
    err = drive_output(BOARD_PIN_LIMIT_EN, 1);
    if (err != ESP_OK) {
        return err;
    }
    err = drive_output(BOARD_PIN_USB_SEL, 1);
    if (err != ESP_OK) {
        return err;
    }
    err = gpio_config(&over_current);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "GPIO%d -> input failed: %s", BOARD_PIN_OVER_CURRENT,
                 esp_err_to_name(err));
        return err;
    }

    ESP_LOGI(TAG, "USB host port power on");
    return ESP_OK;
}

bool board_otg_overcurrent(void)
{
    return gpio_get_level(BOARD_PIN_OVER_CURRENT) != 0;
}
