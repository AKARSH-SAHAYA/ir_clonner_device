#include "ir_transmitter.h"

void ir_transmitter_init(void)
{
    // Configure LEDC timer 0: 38 kHz carrier, 10-bit duty resolution
    ledc_timer_config_t timer = {
        .speed_mode      = LEDC_HIGH_SPEED_MODE,
        .timer_num       = LEDC_TIMER_0,
        .duty_resolution = LEDC_TIMER_10_BIT,
        .freq_hz         = 38000,
        .clk_cfg         = LEDC_AUTO_CLK,
    };
    ledc_timer_config(&timer);

    // Channel 1 drives IR_TX_PIN; duty starts at 0 (LED off)
    ledc_channel_config_t channel = {
        .gpio_num   = IR_TX_PIN,
        .speed_mode = LEDC_HIGH_SPEED_MODE,
        .channel    = LEDC_CHANNEL_1,
        .timer_sel  = LEDC_TIMER_0,
        .duty       = 0,
        .hpoint     = 0,
    };
    ledc_channel_config(&channel);
}

void ir_signal_send(const uint16_t *signal, int length)
{
    // Enter a critical section so FreeRTOS task switches cannot disturb the
    // microsecond-level timing of the mark/space sequence.
    portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
    taskENTER_CRITICAL(&mux);

    for (int i = 0; i < length; i++) {
        // Even indices are marks (carrier on at 50% duty); odd are spaces (off)
        uint32_t duty = (i % 2 == 0) ? 512 : 0;
        ledc_set_duty(LEDC_HIGH_SPEED_MODE, LEDC_CHANNEL_1, duty);
        ledc_update_duty(LEDC_HIGH_SPEED_MODE, LEDC_CHANNEL_1);
        esp_rom_delay_us(signal[i]);
    }

    // Ensure the LED is off after the last pulse
    ledc_set_duty(LEDC_HIGH_SPEED_MODE, LEDC_CHANNEL_1, 0);
    ledc_update_duty(LEDC_HIGH_SPEED_MODE, LEDC_CHANNEL_1);

    taskEXIT_CRITICAL(&mux);
}
