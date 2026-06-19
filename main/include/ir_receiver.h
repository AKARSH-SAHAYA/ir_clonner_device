#pragma once

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <driver/gpio.h>
#include <esp_timer.h>
#include <stdint.h>
#include <stdbool.h>

// GPIO pin connected to the output of the IR receiver module (e.g. TSOP4838)
#define IR_RX_PIN      GPIO_NUM_12

// Maximum number of edge timestamps that can be captured in one burst
#define IR_BUFFER_SIZE 512

// Silence duration (µs) after the last edge that marks end-of-signal
#define IR_TIMEOUT_US  50000

// Initialise GPIO, install the edge ISR, and start the polling task.
// Must be called once before ir_receiver_start().
void ir_receiver_init(void);

// Arm the receiver: clears buffers and enables the edge interrupt.
void ir_receiver_start(void);

// Disarm the receiver and disable the edge interrupt.
void ir_receiver_stop(void);

// Non-blocking check for a completed capture.
// Returns true and copies the pulse-width array into buf/len when a signal
// is ready; returns false immediately if no signal has been captured yet.
bool ir_take_signal(uint16_t *buf, uint16_t *len);
