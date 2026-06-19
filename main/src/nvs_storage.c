#include "nvs_storage.h"
#include "nvs_flash.h"
#include "nvs.h"
#include <string.h>

// NVS namespace used for all IR signal keys
#define NVS_NS "orbit_ir"

// In-RAM cache of the signal count to avoid an NVS read on every keypad poll
static uint8_t g_count = 0;

// Build the NVS key for signal at index: "s0", "s1", …, "s9"
static void signal_key(uint8_t idx, char *out)
{
    out[0] = 's';
    out[1] = '0' + idx;
    out[2] = '\0';
}

esp_err_t nvs_ir_init(void)
{
    esp_err_t ret = nvs_flash_init();
    // Erase and reinitialise if the partition is full or has a layout mismatch
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase();
        ret = nvs_flash_init();
    }
    if (ret != ESP_OK) return ret;

    // Load the persisted count; default to 0 if the key does not exist yet
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READONLY, &h) == ESP_OK) {
        nvs_get_u8(h, "cnt", &g_count);
        nvs_close(h);
    } else {
        g_count = 0;
    }
    return ESP_OK;
}

esp_err_t nvs_ir_save(const uint16_t *data, uint16_t len)
{
    if (g_count >= NVS_MAX_SIGNALS) return ESP_ERR_NO_MEM;
    if (len > NVS_MAX_SIGNAL_LEN)   len = NVS_MAX_SIGNAL_LEN;

    nvs_handle_t h;
    esp_err_t ret = nvs_open(NVS_NS, NVS_READWRITE, &h);
    if (ret != ESP_OK) return ret;

    char key[4];
    signal_key(g_count, key);
    ret = nvs_set_blob(h, key, data, len * sizeof(uint16_t));
    if (ret == ESP_OK) ret = nvs_set_u8(h, "cnt", ++g_count);  // increment persisted count atomically
    if (ret == ESP_OK) ret = nvs_commit(h);
    nvs_close(h);
    return ret;
}

esp_err_t nvs_ir_load(uint8_t index, uint16_t *buf, uint16_t *len)
{
    if (index >= g_count) return ESP_ERR_INVALID_ARG;

    nvs_handle_t h;
    esp_err_t ret = nvs_open(NVS_NS, NVS_READONLY, &h);
    if (ret != ESP_OK) return ret;

    char key[4];
    signal_key(index, key);
    size_t size = NVS_MAX_SIGNAL_LEN * sizeof(uint16_t);
    ret = nvs_get_blob(h, key, buf, &size);
    if (ret == ESP_OK) *len = (uint16_t)(size / sizeof(uint16_t));
    nvs_close(h);
    return ret;
}

uint8_t nvs_ir_count(void)
{
    return g_count;
}

esp_err_t nvs_ir_wipe(void)
{
    nvs_handle_t h;
    esp_err_t ret = nvs_open(NVS_NS, NVS_READWRITE, &h);
    if (ret != ESP_OK) return ret;
    ret = nvs_erase_all(h);
    if (ret == ESP_OK) ret = nvs_commit(h);
    nvs_close(h);
    g_count = 0;
    return ret;
}
