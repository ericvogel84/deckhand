#include "deck_core.h"

#include "esp_log.h"

static const char *TAG = "deckhand";

void app_main(void)
{
    char banner[64];
    int written = deck_core_boot_banner(banner, sizeof banner);

    if (written < 0) {
        ESP_LOGE(TAG, "boot banner did not fit in %u bytes",
                 (unsigned)sizeof banner);
        return;
    }

    ESP_LOGI(TAG, "%s", banner);
}
