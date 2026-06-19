#pragma once

#include <freertos/FreeRTOS.h>
#include <stdint.h>
#include "driver/ledc.h"
#include "esp_rom_sys.h"

// GPIO pin driving the IR LED (through a transistor / gate driver)
#define IR_TX_PIN GPIO_NUM_23

// Configure LEDC timer 0 / channel 1 for a 38 kHz carrier at 10-bit resolution.
// Must be called once before ir_signal_send().
void ir_transmitter_init(void);

// Replay a captured signal.
// signal[] is an array of pulse widths in microseconds (alternating mark/space
// starting with a mark). Transmission runs inside a critical section to keep
// timing accurate; this blocks all other tasks for the duration of the signal.
void ir_signal_send(const uint16_t *signal, int length);
