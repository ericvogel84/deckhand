/*
 * T-011: ESP32-S3 Wi-Fi station glue.
 *
 * Joins the configured 2.4 GHz network, retries forever on disconnect, and
 * exposes whether the station currently has an IP address. All decisions
 * about what to show or do with the network run elsewhere.
 */
#include "net_wifi.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_netif_ip_addr.h"
#include "esp_wifi.h"
#include "nvs_flash.h"

static const char *TAG = "net_wifi";

static volatile bool s_connected;
/* True once a disconnect reason has been logged since the last connection. */
static bool s_disconnect_logged;
/* Setup mode: the station never joins a network, so never reconnect. */
static bool s_setup_mode;

static esp_err_t init_nvs(void)
{
    esp_err_t err = nvs_flash_init();

    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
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

static void wifi_event_handler(void *arg, esp_event_base_t event_base,
                               int32_t event_id, void *event_data)
{
    (void)arg;

    if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_DISCONNECTED) {
        const wifi_event_sta_disconnected_t *event = event_data;
        esp_err_t err;

        s_connected = false;
        if (s_setup_mode) {
            return;
        }
        if (!s_disconnect_logged) {
            ESP_LOGW(TAG, "Wi-Fi disconnected (reason %d), retrying",
                     event != NULL ? event->reason : -1);
            s_disconnect_logged = true;
        }
        err = esp_wifi_connect();
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "Wi-Fi reconnect failed: %s", esp_err_to_name(err));
        }
    } else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
        const ip_event_got_ip_t *event = event_data;

        s_connected = true;
        s_disconnect_logged = false;
        ESP_LOGI(TAG, "Wi-Fi connected, IP " IPSTR, IP2STR(&event->ip_info.ip));
    }
}

/* Copy a NUL-terminated string into a fixed ESP-IDF byte field; reject overflow. */
static esp_err_t copy_wifi_string(uint8_t *dst, size_t size, const char *src,
                                  const char *name)
{
    int written = snprintf((char *)dst, size, "%s", src);

    if (written < 0 || (size_t)written >= size) {
        ESP_LOGE(TAG, "%s is too long for the Wi-Fi stack", name);
        return ESP_ERR_INVALID_SIZE;
    }
    return ESP_OK;
}

/* NVS, netif, event loop and the Wi-Fi driver: the steps both start modes share.
 * The station netif always comes up; with_ap also brings up the access point netif. */
static esp_err_t init_stack(bool with_ap)
{
    wifi_init_config_t init_config = WIFI_INIT_CONFIG_DEFAULT();
    esp_err_t err;

    err = init_nvs();
    if (err != ESP_OK) {
        return err;
    }

    err = esp_netif_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_netif_init failed: %s", esp_err_to_name(err));
        return err;
    }

    err = esp_event_loop_create_default();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(TAG, "creating the default event loop failed: %s", esp_err_to_name(err));
        return err;
    }

    if (with_ap && esp_netif_create_default_wifi_ap() == NULL) {
        ESP_LOGE(TAG, "creating the default Wi-Fi access point netif failed");
        return ESP_FAIL;
    }

    if (esp_netif_create_default_wifi_sta() == NULL) {
        ESP_LOGE(TAG, "creating the default Wi-Fi station netif failed");
        return ESP_FAIL;
    }

    err = esp_wifi_init(&init_config);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_wifi_init failed: %s", esp_err_to_name(err));
        return err;
    }

    err = esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID,
                                              &wifi_event_handler, NULL, NULL);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "registering the Wi-Fi event handler failed: %s", esp_err_to_name(err));
        return err;
    }

    err = esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP,
                                              &wifi_event_handler, NULL, NULL);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "registering the IP event handler failed: %s", esp_err_to_name(err));
        return err;
    }
    return ESP_OK;
}

esp_err_t net_wifi_start(const char *ssid, const char *password)
{
    wifi_config_t wifi_config = {0};
    esp_err_t err;

    if (ssid == NULL || ssid[0] == '\0') {
        ESP_LOGE(TAG, "no wifi_ssid in the settings");
        return ESP_ERR_INVALID_ARG;
    }
    if (password == NULL) {
        password = "";
    }

    err = init_stack(false);
    if (err != ESP_OK) {
        return err;
    }

    err = copy_wifi_string(wifi_config.sta.ssid, sizeof wifi_config.sta.ssid, ssid,
                           "wifi_ssid");
    if (err != ESP_OK) {
        return err;
    }
    err = copy_wifi_string(wifi_config.sta.password, sizeof wifi_config.sta.password,
                           password, "wifi_password");
    if (err != ESP_OK) {
        return err;
    }

    err = esp_wifi_set_mode(WIFI_MODE_STA);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "setting station mode failed: %s", esp_err_to_name(err));
        return err;
    }

    err = esp_wifi_set_config(WIFI_IF_STA, &wifi_config);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "setting the Wi-Fi configuration failed: %s", esp_err_to_name(err));
        return err;
    }

    err = esp_wifi_start();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "starting Wi-Fi failed: %s", esp_err_to_name(err));
        return err;
    }

    err = esp_wifi_connect();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Wi-Fi connect failed: %s", esp_err_to_name(err));
        return err;
    }
    return ESP_OK;
}

esp_err_t net_wifi_start_setup(const char *ssid, const char *password)
{
    wifi_config_t ap_config = {0};
    esp_err_t err;

    if (ssid == NULL || ssid[0] == '\0') {
        ESP_LOGE(TAG, "no setup network name");
        return ESP_ERR_INVALID_ARG;
    }
    if (password == NULL || strlen(password) < 8) {
        ESP_LOGE(TAG, "the setup credentials are invalid");
        return ESP_ERR_INVALID_ARG;
    }

    err = init_stack(true);
    if (err != ESP_OK) {
        return err;
    }

    err = copy_wifi_string(ap_config.ap.ssid, sizeof ap_config.ap.ssid, ssid,
                           "setup network name");
    if (err != ESP_OK) {
        return err;
    }
    err = copy_wifi_string(ap_config.ap.password, sizeof ap_config.ap.password,
                           password, "setup credentials");
    if (err != ESP_OK) {
        return err;
    }
    ap_config.ap.ssid_len = (uint8_t)strlen(ssid);
    ap_config.ap.authmode = WIFI_AUTH_WPA2_PSK;
    ap_config.ap.channel = 1;
    ap_config.ap.max_connection = 4;

    s_setup_mode = true;
    err = esp_wifi_set_mode(WIFI_MODE_APSTA);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "setting access point mode failed: %s", esp_err_to_name(err));
        return err;
    }

    err = esp_wifi_set_config(WIFI_IF_AP, &ap_config);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "setting the access point configuration failed: %s",
                 esp_err_to_name(err));
        return err;
    }

    /* The station interface is only there so the scan page can list networks;
     * it never joins one in setup mode. */
    err = esp_wifi_start();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "starting the access point failed: %s", esp_err_to_name(err));
        return err;
    }
    ESP_LOGI(TAG, "setup access point started");
    return ESP_OK;
}

bool net_wifi_is_connected(void)
{
    return s_connected;
}
