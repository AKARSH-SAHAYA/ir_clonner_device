#include "ir_receiver.h"
#include "freertos/semphr.h"
#include <string.h>

// Edge timestamps collected by the ISR (one entry per rising or falling edge)
static volatile uint16_t s_edge_count = 0;
static volatile uint64_t s_timestamps[IR_BUFFER_SIZE];

// Set to true by ir_receiver_start(); cleared by the poll task when done
static volatile bool     s_armed = false;

// Processed pulse-width buffer and its length, written by the poll task
static uint16_t          s_signal_buf[IR_BUFFER_SIZE];
static uint16_t          s_signal_len = 0;

// Given once by the poll task when a complete signal has been processed
static SemaphoreHandle_t s_ready;

// ISR: record the timestamp of every edge while the receiver is armed.
// Runs from IRAM so it is safe even if the flash cache is busy.
static void IRAM_ATTR isr_edge(void *arg)
{
    if (s_armed && s_edge_count < IR_BUFFER_SIZE)
        s_timestamps[s_edge_count++] = esp_timer_get_time();
}

// Poll task: checks every 10 ms whether the signal has gone silent long enough
// to be considered complete, then converts raw timestamps to pulse widths.
static void ir_poll_task(void *arg)
{
    while (1) {
        if (s_armed && s_edge_count > 0) {
            uint16_t count   = s_edge_count;
            uint64_t elapsed = esp_timer_get_time() - s_timestamps[count - 1];

            if (elapsed > IR_TIMEOUT_US || count >= IR_BUFFER_SIZE) {
                gpio_intr_disable(IR_RX_PIN);
                s_armed = false;

                // Convert consecutive timestamps to inter-edge durations (µs)
                uint16_t n = count - 1;
                for (uint16_t i = 0; i < n; i++) {
                    uint64_t us = s_timestamps[i + 1] - s_timestamps[i];
                    // Clamp to uint16_t max; real IR pulses are always shorter
                    s_signal_buf[i] = (us > 65535) ? 65535 : (uint16_t)us;
                }
                s_signal_len = n;
                s_edge_count = 0;
                xSemaphoreGive(s_ready);
            }
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

void ir_receiver_init(void)
{
    s_ready = xSemaphoreCreateBinary();

    gpio_config_t cfg = {
        .intr_type    = GPIO_INTR_ANYEDGE,
        .mode         = GPIO_MODE_INPUT,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .pull_up_en   = GPIO_PULLUP_DISABLE,
        .pin_bit_mask = (1ULL << IR_RX_PIN),
    };
    gpio_config(&cfg);
    gpio_install_isr_service(0);
    gpio_isr_handler_add(IR_RX_PIN, isr_edge, NULL);
    gpio_intr_disable(IR_RX_PIN);  // stay disabled until ir_receiver_start()

    xTaskCreate(ir_poll_task, "ir_rx", 2048, NULL, 4, NULL);
}

void ir_receiver_start(void)
{
    s_signal_len = 0;
    s_edge_count = 0;
    s_armed      = true;
    gpio_intr_enable(IR_RX_PIN);
}

void ir_receiver_stop(void)
{
    s_armed = false;
    gpio_intr_disable(IR_RX_PIN);
    s_edge_count = 0;
}

bool ir_take_signal(uint16_t *buf, uint16_t *len)
{
    // Non-blocking take: returns false immediately if no signal is ready
    if (xSemaphoreTake(s_ready, 0) != pdTRUE) return false;
    memcpy(buf, s_signal_buf, s_signal_len * sizeof(uint16_t));
    *len = s_signal_len;
    return true;
}
