#include "settings_store.h"

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "nvs.h"
#include "nvs_flash.h"

#include "deck_config.h"

#define STORE_NAMESPACE "deckhand"
#define STORE_KEY_TEXT  "conf"
#define STORE_KEY_SEED  "seed"
#define STORE_KEY_SETUP "setup"

/* Long enough for the HTTP reply of an apply to reach the browser first. */
#define STORE_RESTART_DELAY_US (1 * 1000 * 1000)

static const char *TAG = "settings_store";

/* Holds the formatted settings while an apply saves them; kept off the HTTP task's stack. */
static char s_apply_text[CFG_TEXT_MAX];

/* Reused so an apply can be retried before the restart happens. */
static esp_timer_handle_t s_restart_timer;

esp_err_t settings_store_init(void)
{
    esp_err_t err = nvs_flash_init();

    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_LOGW(TAG, "re-initialising NVS (%s)", esp_err_to_name(err));
        err = nvs_flash_erase();
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "erasing NVS failed: %s", esp_err_to_name(err));
            return err;
        }
        err = nvs_flash_init();
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "starting NVS failed: %s", esp_err_to_name(err));
    }
    return err;
}

/* The seed stored with the settings; 0 when nothing is saved. 0 on success, -1 on error. */
static int read_seed(uint32_t *seed_hash)
{
    nvs_handle_t handle;
    uint32_t seed = 0;
    esp_err_t err;

    err = nvs_open(STORE_NAMESPACE, NVS_READONLY, &handle);
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        *seed_hash = 0;
        return 0;
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "opening the settings store failed: %s", esp_err_to_name(err));
        return -1;
    }

    err = nvs_get_u32(handle, STORE_KEY_SEED, &seed);
    nvs_close(handle);
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        seed = 0;
    } else if (err != ESP_OK) {
        ESP_LOGE(TAG, "reading the settings seed failed: %s", esp_err_to_name(err));
        return -1;
    }
    *seed_hash = seed;
    return 0;
}

int settings_store_load(char *text, size_t size, uint32_t *seed_hash)
{
    nvs_handle_t handle;
    size_t len = size;
    uint32_t seed = 0;
    esp_err_t err;

    if (text == NULL || size == 0) {
        return -1;
    }
    text[0] = '\0';

    err = nvs_open(STORE_NAMESPACE, NVS_READONLY, &handle);
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        if (seed_hash != NULL) {
            *seed_hash = 0;
        }
        return 0;
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "opening the settings store failed: %s", esp_err_to_name(err));
        return -1;
    }

    err = nvs_get_blob(handle, STORE_KEY_TEXT, text, &len);
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        nvs_close(handle);
        if (seed_hash != NULL) {
            *seed_hash = 0;
        }
        return 0;
    }
    if (err == ESP_ERR_NVS_INVALID_LENGTH) {
        ESP_LOGE(TAG, "the saved settings need %u bytes, only %u are available",
                 (unsigned)len, (unsigned)size);
        nvs_close(handle);
        return -1;
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "reading the saved settings failed: %s", esp_err_to_name(err));
        nvs_close(handle);
        return -1;
    }

    if (len == 0) {
        ESP_LOGE(TAG, "the saved settings are empty");
        nvs_close(handle);
        return -1;
    }
    /* The blob holds its NUL; terminate a corrupted tail rather than read past it. */
    if (text[len - 1] != '\0') {
        if (len >= size) {
            ESP_LOGE(TAG, "the saved settings are not terminated and do not fit");
            nvs_close(handle);
            return -1;
        }
        text[len] = '\0';
    }

    err = nvs_get_u32(handle, STORE_KEY_SEED, &seed);
    nvs_close(handle);
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        seed = 0;
    } else if (err != ESP_OK) {
        ESP_LOGE(TAG, "reading the settings seed failed: %s", esp_err_to_name(err));
        return -1;
    }
    if (seed_hash != NULL) {
        *seed_hash = seed;
    }
    return 1;
}

int settings_store_save(const char *text, uint32_t seed_hash)
{
    nvs_handle_t handle;
    esp_err_t err;

    if (text == NULL) {
        return -1;
    }

    err = nvs_open(STORE_NAMESPACE, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "opening the settings store failed: %s", esp_err_to_name(err));
        return -1;
    }

    err = nvs_set_blob(handle, STORE_KEY_TEXT, text, strlen(text) + 1);
    if (err == ESP_OK) {
        err = nvs_set_u32(handle, STORE_KEY_SEED, seed_hash);
    }
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "saving the settings failed: %s", esp_err_to_name(err));
        return -1;
    }
    return 0;
}

int settings_store_request_setup(bool on)
{
    nvs_handle_t handle;
    esp_err_t err;

    err = nvs_open(STORE_NAMESPACE, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "opening the settings store failed: %s", esp_err_to_name(err));
        return -1;
    }

    err = nvs_set_u8(handle, STORE_KEY_SETUP, on ? 1 : 0);
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "saving the setup request failed: %s", esp_err_to_name(err));
        return -1;
    }
    return 0;
}

bool settings_store_setup_requested(void)
{
    nvs_handle_t handle;
    uint8_t value = 0;
    esp_err_t err;

    err = nvs_open(STORE_NAMESPACE, NVS_READONLY, &handle);
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        return false;
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "opening the settings store failed: %s", esp_err_to_name(err));
        return false;
    }

    err = nvs_get_u8(handle, STORE_KEY_SETUP, &value);
    nvs_close(handle);
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        return false;
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "reading the setup request failed: %s", esp_err_to_name(err));
        return false;
    }
    return value != 0;
}

static void restart_timer_cb(void *arg)
{
    (void)arg;
    esp_restart();
}

static int schedule_restart(void)
{
    esp_err_t err;

    if (s_restart_timer == NULL) {
        const esp_timer_create_args_t args = {
            .callback = &restart_timer_cb,
            .arg = NULL,
            .name = "settings_restart",
        };

        err = esp_timer_create(&args, &s_restart_timer);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "creating the restart timer failed: %s", esp_err_to_name(err));
            s_restart_timer = NULL;
            return -1;
        }
    }

    err = esp_timer_start_once(s_restart_timer, STORE_RESTART_DELAY_US);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "starting the restart timer failed: %s", esp_err_to_name(err));
        return -1;
    }
    return 0;
}

int settings_store_apply(const deck_config_t *cfg)
{
    uint32_t seed_hash;
    int rc;

    if (cfg == NULL) {
        return -1;
    }

    rc = deck_config_format(cfg, s_apply_text, sizeof s_apply_text);
    if (rc < 0) {
        ESP_LOGE(TAG, "formatting the new settings failed (%d)", rc);
        return -1;
    }
    if (read_seed(&seed_hash) != 0) {
        return -1;
    }
    if (settings_store_save(s_apply_text, seed_hash) != 0) {
        return -1;
    }
    /* Saved for good: the next boot belongs on the home network, not in setup mode. */
    if (settings_store_request_setup(false) != 0) {
        return -1;
    }
    if (schedule_restart() != 0) {
        return -1;
    }
    ESP_LOGI(TAG, "settings saved, restarting");
    return 0;
}
