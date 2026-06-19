#pragma once

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "driver/gpio.h"

// GPIO pins for the three navigation buttons (active-low, internal pull-up)
#define BUTTON_UP_PIN       GPIO_NUM_5
#define BUTTON_DOWN_PIN     GPIO_NUM_18
#define BUTTON_OK_PIN       GPIO_NUM_19

// Bitmask used by gpio_config to configure all three pins at once
#define GPIO_INPUT_PIN_SEL  ((1ULL<<BUTTON_UP_PIN) | (1ULL<<BUTTON_DOWN_PIN) | (1ULL<<BUTTON_OK_PIN))

// Key codes produced by the keypad module
typedef enum {
    KEY_NONE = 0,
    KEY_NAV_UP,
    KEY_NAV_DOWN,
    KEY_NAV_OK,
} keypad_key_t;

// Configure GPIO pins with pull-ups, create the key queue, and start the
// polling / debounce task.  Call once at startup.
void         keypad_init(void);

// Non-blocking: returns the next key from the queue, or KEY_NONE if empty.
keypad_key_t keypad_get_key(void);
