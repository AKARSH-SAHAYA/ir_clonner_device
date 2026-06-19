# ORBIT — IR Cloner Device

A portable IR remote cloner built on the ESP32. It captures infrared signals from any remote control, stores them in non-volatile memory, and replays them on demand — all controlled through a 3-button keypad and a 128×64 OLED display.

---

## Features

- **Record** any IR remote signal (NEC, RC5, Samsung, raw — protocol-agnostic)
- **Replay** stored signals with one button press
- **Store up to 10 signals** in flash memory that persists across power cycles
- **Wipe** all stored signals from the menu
- 128×64 SSD1306 OLED display driven by LVGL
- Software-debounced 3-button keypad (UP / DOWN / OK)

---

## Hardware

| Component | Part |
|-----------|------|
| MCU | ESP32 (any variant with two cores) |
| Display | SSD1306 128×64 OLED (I²C) |
| IR receiver | TSOP4838 or compatible 38 kHz demodulator |
| IR LED | 940 nm IR LED + NPN transistor / gate driver |
| Buttons | 3 × momentary push-buttons (active-low) |

### Pin Map

| Signal | GPIO |
|--------|------|
| I²C SDA | 21 |
| I²C SCL | 22 |
| IR Receiver | 12 |
| IR LED (LEDC) | 23 |
| Button UP | 5 |
| Button DOWN | 18 |
| Button OK | 19 |

---

## Project Structure

```
main/
├── main.c                  # App entry point, LVGL setup, state machine
├── src/
│   ├── ir_receiver.c       # Edge-capture ISR + polling task
│   ├── ir_transmitter.c    # 38 kHz LEDC carrier + signal replay
│   ├── keypad.c            # Button polling + debounce task
│   └── nvs_storage.c       # NVS-backed IR signal persistence
└── include/
    ├── ir_receiver.h
    ├── ir_transmitter.h
    ├── keypad.h
    └── nvs_storage.h
```

---

## How It Works

### Recording
1. The user selects **Record Signal** from the menu and presses OK.
2. `ir_receiver_start()` arms a GPIO edge interrupt on the IR receiver pin.
3. An ISR records the timestamp (`esp_timer_get_time()`) of every rising and falling edge into a ring buffer.
4. A background polling task checks every 10 ms whether the signal has been silent for more than 50 ms (end-of-burst). When it has, the timestamps are converted to **inter-edge durations in microseconds** (pulse widths).
5. The pulse-width array is saved to NVS flash.

### Replaying
1. The stored pulse-width array is loaded from NVS.
2. `ir_signal_send()` iterates through the array, toggling a 38 kHz LEDC carrier on (mark) and off (space) for each duration. The entire loop runs inside a FreeRTOS critical section to preserve microsecond timing accuracy.

### Display Architecture
Two tasks run pinned to CPU 1:

- **`lvgl_task`** calls `lv_timer_handler()` every 10 ms under a mutex.
- **`oled_task`** waits on a binary semaphore and pushes the SSD1306 framebuffer over I²C.

The LVGL flush callback converts pixel data into the SSD1306 page-major format and posts the semaphore, keeping I²C traffic entirely off the LVGL rendering path.

---

## Building & Flashing

Requires **ESP-IDF v5.x**.

```bash
# Configure target (if needed)
idf.py set-target esp32

# Build
idf.py build

# Flash and monitor
idf.py -p /dev/ttyUSB0 flash monitor
```

---

## Dependencies

Managed via the ESP-IDF Component Manager (`idf_component.yml`):

- `lvgl/lvgl` — embedded graphics library
- `ssd1306` — SSD1306 I²C driver with external framebuffer support

---

## License

Public Domain / CC0
