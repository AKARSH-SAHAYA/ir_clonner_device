#include "keypad.h"
#include "esp_log.h"

static const char *TAG = "KEYPAD";
static QueueHandle_t keypad_queue = NULL;

// Polling task: scans all three buttons every 50 ms.
// The 50 ms period serves as the hardware debounce window — a button must be
// held low for a full period before its key code is queued, and released
// before it can fire again.
static void keypad_task(void *pvParameters)
{
    bool up_pressed   = false;
    bool down_pressed = false;
    bool ok_pressed   = false;

    while (1) {
        // UP button — active low (internal pull-up)
        if (gpio_get_level(BUTTON_UP_PIN) == 0) {
            if (!up_pressed) {
                keypad_key_t key = KEY_NAV_UP;
                xQueueSend(keypad_queue, &key, 0);
                up_pressed = true;
            }
        } else {
            up_pressed = false;
        }

        // DOWN button
        if (gpio_get_level(BUTTON_DOWN_PIN) == 0) {
            if (!down_pressed) {
                keypad_key_t key = KEY_NAV_DOWN;
                xQueueSend(keypad_queue, &key, 0);
                down_pressed = true;
            }
        } else {
            down_pressed = false;
        }

        // OK button
        if (gpio_get_level(BUTTON_OK_PIN) == 0) {
            if (!ok_pressed) {
                keypad_key_t key = KEY_NAV_OK;
                xQueueSend(keypad_queue, &key, 0);
                ok_pressed = true;
            }
        } else {
            ok_pressed = false;
        }

        vTaskDelay(pdMS_TO_TICKS(50));
    }
}

void keypad_init(void)
{
    // Configure all three button pins as inputs with internal pull-ups
    gpio_config_t io_conf = {
        .intr_type    = GPIO_INTR_DISABLE,
        .mode         = GPIO_MODE_INPUT,
        .pin_bit_mask = GPIO_INPUT_PIN_SEL,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .pull_up_en   = GPIO_PULLUP_ENABLE,
    };
    gpio_config(&io_conf);

    // Queue holds up to 10 pending key events
    keypad_queue = xQueueCreate(10, sizeof(keypad_key_t));
    if (keypad_queue == NULL) {
        ESP_LOGE(TAG, "Failed to create keypad queue");
        return;
    }

    xTaskCreate(keypad_task, "keypad_task", 2048, NULL, 2, NULL);
}

keypad_key_t keypad_get_key(void)
{
    keypad_key_t key = KEY_NONE;
    // Non-blocking receive — returns KEY_NONE immediately if queue is empty
    if (keypad_queue != NULL)
        xQueueReceive(keypad_queue, &key, 0);
    return key;
}
