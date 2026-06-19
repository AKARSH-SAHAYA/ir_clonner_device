#pragma once

#include "esp_err.h"
#include <stdint.h>

// Maximum number of IR signals that can be stored simultaneously
#define NVS_MAX_SIGNALS    10

// Maximum number of pulse widths per stored signal (matches IR_BUFFER_SIZE)
#define NVS_MAX_SIGNAL_LEN 512

// Initialise NVS flash (erases and reinitialises if the partition is full or
// has a version mismatch) and reads the stored signal count into RAM.
esp_err_t nvs_ir_init(void);

// Append a new signal to NVS.  Returns ESP_ERR_NO_MEM if the slot limit is
// reached.  Signals longer than NVS_MAX_SIGNAL_LEN are silently truncated.
esp_err_t nvs_ir_save(const uint16_t *data, uint16_t len);

// Load signal at index into buf.  Sets *len to the number of pulse widths read.
esp_err_t nvs_ir_load(uint8_t index, uint16_t *buf, uint16_t *len);

// Return the number of signals currently stored.
uint8_t   nvs_ir_count(void);

// Erase all stored signals and reset the count to zero.
esp_err_t nvs_ir_wipe(void);
