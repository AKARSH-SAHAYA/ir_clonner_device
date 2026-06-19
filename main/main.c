#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "driver/i2c_master.h"
#include "esp_log.h"
#include "lvgl.h"
#include "ssd1306.h"
#include "ir_receiver.h"
#include "ir_transmitter.h"
#include "keypad.h"
#include "nvs_storage.h"

// ─── Pin / address config ──────────────────────────────────────────────────
#define I2C_SDA_IO    GPIO_NUM_21
#define I2C_SCL_IO    GPIO_NUM_22
#define OLED_I2C_ADDR 0x3C

// ─── LVGL ─────────────────────────────────────────────────────────────────
#define LVGL_HOR_RES 128
#define LVGL_VER_RES 64

static lv_color_t        g_lvgl_buf[LVGL_HOR_RES * LVGL_VER_RES];
static lv_disp_draw_buf_t g_draw_buf;
static lv_disp_drv_t      g_disp_drv;
static SemaphoreHandle_t  g_lvgl_mutex;
static ssd1306_handle_t   g_oled;

// SSD1306 framebuffer in page-major format (8 rows per page, 128 columns)
static uint8_t g_fb[LVGL_HOR_RES * (LVGL_VER_RES / 8)];

// Binary semaphore: flush_cb posts it so oled_task knows a new frame is ready
static SemaphoreHandle_t g_oled_sem;

#define LVGL_LOCK()   xSemaphoreTake(g_lvgl_mutex, portMAX_DELAY)
#define LVGL_UNLOCK() xSemaphoreGive(g_lvgl_mutex)

// LVGL flush callback: converts the 1-bit LVGL pixel buffer into the SSD1306
// page-major framebuffer, then signals oled_task.  I2C is intentionally kept
// out of this callback so that lvgl_task never blocks on bus transactions.
static void oled_flush_cb(lv_disp_drv_t *drv, const lv_area_t *area, lv_color_t *px)
{
    for (int32_t y = area->y1; y <= area->y2; y++) {
        for (int32_t x = area->x1; x <= area->x2; x++) {
            if (y >= 0 && y < LVGL_VER_RES && x >= 0 && x < LVGL_HOR_RES) {
                int idx = (y / 8) * LVGL_HOR_RES + x;
                uint8_t bit = (uint8_t)(y % 8);
                if (px->full != 0) g_fb[idx] |=  (1u << bit);
                else               g_fb[idx] &= ~(1u << bit);
            }
            px++;
        }
    }
    bool last = lv_disp_flush_is_last(drv);
    lv_disp_flush_ready(drv);
    // Only push to the display after the last flush chunk of a full frame
    if (last)
        xSemaphoreGive(g_oled_sem);
}

// Dedicated I2C task: waits for g_oled_sem and then sends g_fb to the display.
// Running on CPU 1 keeps I2C traffic off the main-loop CPU.
static void oled_task(void *arg)
{
    while (1) {
        if (xSemaphoreTake(g_oled_sem, portMAX_DELAY) == pdTRUE)
            ssd1306_display(g_oled);
    }
}

// LVGL timer task: drives lv_timer_handler every 10 ms under the LVGL mutex.
static void lvgl_task(void *arg)
{
    while (1) {
        lv_tick_inc(10);
        LVGL_LOCK();
        lv_timer_handler();
        LVGL_UNLOCK();
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

static void lvgl_init(void)
{
    g_lvgl_mutex = xSemaphoreCreateMutex();
    g_oled_sem   = xSemaphoreCreateBinary();

    lv_init();
    lv_disp_draw_buf_init(&g_draw_buf, g_lvgl_buf, NULL, LVGL_HOR_RES * LVGL_VER_RES);
    lv_disp_drv_init(&g_disp_drv);
    g_disp_drv.hor_res      = LVGL_HOR_RES;
    g_disp_drv.ver_res      = LVGL_VER_RES;
    g_disp_drv.flush_cb     = oled_flush_cb;
    g_disp_drv.draw_buf     = &g_draw_buf;
    g_disp_drv.full_refresh = 1;   // single flush per frame — no partial updates
    lv_disp_drv_register(&g_disp_drv);

    lv_obj_set_style_bg_color(lv_scr_act(), lv_color_black(), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(lv_scr_act(), LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_clear_flag(lv_scr_act(), LV_OBJ_FLAG_SCROLLABLE);

    // Pin both display tasks to CPU 1 so they never block IDLE0 on CPU 0
    xTaskCreatePinnedToCore(oled_task, "oled", 4096, NULL, 4, NULL, 1);
    xTaskCreatePinnedToCore(lvgl_task, "lvgl", 8192, NULL, 5, NULL, 1);
}

// ─── UI helpers ───────────────────────────────────────────────────────────
// All ui_* functions must be called with LVGL_LOCK held.

static lv_obj_t *make_label(lv_obj_t *parent, const char *text, int x, int y)
{
    lv_obj_t *lbl = lv_label_create(parent);
    lv_label_set_text(lbl, text);
    lv_obj_set_pos(lbl, x, y);
    lv_obj_set_style_text_color(lbl, lv_color_white(), LV_PART_MAIN);
    return lbl;
}

// Reset the active screen to a black background with no children
static void ui_clear(void)
{
    lv_obj_clean(lv_scr_act());
    lv_obj_set_style_bg_color(lv_scr_act(), lv_color_black(), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(lv_scr_act(), LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_clear_flag(lv_scr_act(), LV_OBJ_FLAG_SCROLLABLE);
}

// Splash screen shown for 2 seconds at startup
static void ui_boot(void)
{
    ui_clear();
    lv_obj_t *scr = lv_scr_act();

    // Bordered box around the product name
    lv_obj_t *box = lv_obj_create(scr);
    lv_obj_set_size(box, 48, 20);
    lv_obj_align(box, LV_ALIGN_CENTER, 0, -12);
    lv_obj_set_style_bg_color(box, lv_color_black(), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(box, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_color(box, lv_color_white(), LV_PART_MAIN);
    lv_obj_set_style_border_width(box, 1, LV_PART_MAIN);
    lv_obj_set_style_radius(box, 2, LV_PART_MAIN);
    lv_obj_set_style_pad_all(box, 0, LV_PART_MAIN);
    lv_obj_clear_flag(box, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t *name = make_label(box, "ORBIT", 0, 0);
    lv_obj_align(name, LV_ALIGN_CENTER, 0, 0);
}

// Top-level menu with three options; sel is the currently highlighted index
static void ui_main_menu(int sel)
{
    ui_clear();
    lv_obj_t *scr = lv_scr_act();

    make_label(scr, "-- ORBIT --", 20, 2);

    static const char *items[] = {
        "1. Record Signal",
        "2. Replay Signal",
        "3. Wipe All",
    };
    for (int i = 0; i < 3; i++) {
        char buf[32];
        snprintf(buf, sizeof(buf), "%s%s", (i == sel) ? ">" : " ", items[i]);
        make_label(scr, buf, 2, 16 + i * 14);
    }
}

// Prompt the user to aim their remote and press OK
static void ui_recording_ready(void)
{
    ui_clear();
    lv_obj_t *scr = lv_scr_act();
    make_label(scr, "Point remote at",  6, 10);
    make_label(scr, "receiver, press",  6, 24);
    make_label(scr, "OK to record.",    6, 38);
}

// Shown while the IR receiver is actively listening
static void ui_recording(void)
{
    ui_clear();
    lv_obj_t *scr = lv_scr_act();
    make_label(scr, "Recording...",     12, 20);
    make_label(scr, "Waiting for IR",   8, 36);
}

// Confirmation screen after a successful capture; slot is 1-based
static void ui_recording_done(uint8_t slot)
{
    ui_clear();
    lv_obj_t *scr = lv_scr_act();
    char buf[32];
    snprintf(buf, sizeof(buf), "Signal %d saved!", slot);
    make_label(scr, buf,              6, 18);
    make_label(scr, "Press OK to go", 4, 34);
    make_label(scr, "back.",          4, 48);
}

// Scrollable list of stored signals; sel is the highlighted index (0-based)
static void ui_replay_list(int count, int sel)
{
    ui_clear();
    lv_obj_t *scr = lv_scr_act();
    make_label(scr, "Select signal:", 4, 2);

    for (int i = 0; i < count && i < 4; i++) {
        char buf[32];
        snprintf(buf, sizeof(buf), "%s Signal %d", (i == sel) ? ">" : " ", i + 1);
        make_label(scr, buf, 2, 14 + i * 12);
    }
}

// Shown while the IR signal is being transmitted
static void ui_replaying(int slot)
{
    ui_clear();
    lv_obj_t *scr = lv_scr_act();
    char buf[32];
    snprintf(buf, sizeof(buf), "Sending signal %d", slot + 1);
    make_label(scr, buf, 4, 24);
}

// Post-transmission screen; OK resends, DOWN goes back to the list
static void ui_replay_done(void)
{
    ui_clear();
    lv_obj_t *scr = lv_scr_act();
    make_label(scr, "Signal Sent!",   20, 16);
    make_label(scr, "OK : Send again", 2, 34);
    make_label(scr, "DN : Back",       2, 48);
}

// Confirmation prompt before erasing all stored signals
static void ui_wipe_confirm(void)
{
    ui_clear();
    lv_obj_t *scr = lv_scr_act();
    make_label(scr, "Wipe ALL signals?", 2,  8);
    make_label(scr, "Press OK confirm", 4, 26);
}

// Shown briefly after NVS has been erased
static void ui_wipe_done(void)
{
    ui_clear();
    lv_obj_t *scr = lv_scr_act();
    make_label(scr, "All signals", 18, 18);
    make_label(scr, "wiped!",      36, 32);
}

// Shown when the user tries to replay but no signals have been saved yet
static void ui_no_signals(void)
{
    ui_clear();
    lv_obj_t *scr = lv_scr_act();
    make_label(scr, "No signals stored.", 2, 20);
    make_label(scr, "Press OK to go back", 0, 36);
}

// ─── App state machine ────────────────────────────────────────────────────
typedef enum {
    S_BOOT,           // startup splash
    S_MAIN_MENU,      // top-level menu
    S_RECORD_READY,   // "aim remote and press OK"
    S_RECORDING,      // IR receiver armed, waiting for capture
    S_RECORD_DONE,    // capture complete, signal saved
    S_REPLAY_LIST,    // browsing saved signals
    S_REPLAYING,      // transmitting a signal
    S_REPLAY_DONE,    // transmission complete
    S_WIPE_CONFIRM,   // asking the user to confirm wipe
    S_WIPE_DONE,      // NVS erased
    S_NO_SIGNALS,     // tried to replay with nothing stored
} app_state_t;

// Shared capture buffer used for both receive and transmit
static uint16_t g_capture_buf[IR_BUFFER_SIZE];

void app_main(void)
{
    // ── Hardware init ────────────────────────────────────────────────────
    i2c_master_bus_config_t bus_cfg = {
        .clk_source              = I2C_CLK_SRC_DEFAULT,
        .i2c_port                = I2C_NUM_0,
        .scl_io_num              = I2C_SCL_IO,
        .sda_io_num              = I2C_SDA_IO,
        .glitch_ignore_cnt       = 7,
        .flags.enable_internal_pullup = true,
    };
    i2c_master_bus_handle_t bus;
    ESP_ERROR_CHECK(i2c_new_master_bus(&bus_cfg, &bus));

    memset(g_fb, 0, sizeof(g_fb));  // start with all pixels off

    // Pass g_fb directly so the flush callback writes into the SSD1306 buffer
    ssd1306_config_t oled_cfg = {
        .bus    = SSD1306_I2C,
        .width  = LVGL_HOR_RES,
        .height = LVGL_VER_RES,
        .fb     = g_fb,
        .fb_len = sizeof(g_fb),
        .iface.i2c = {
            .port     = I2C_NUM_0,
            .addr     = OLED_I2C_ADDR,
            .rst_gpio = GPIO_NUM_NC,
        },
    };
    ESP_ERROR_CHECK(ssd1306_new_i2c(&oled_cfg, &g_oled));

    keypad_init();
    ir_receiver_init();
    ir_transmitter_init();
    ESP_ERROR_CHECK(nvs_ir_init());

    // ── LVGL init ────────────────────────────────────────────────────────
    lvgl_init();

    // ── Boot screen ──────────────────────────────────────────────────────
    LVGL_LOCK();
    ui_boot();
    LVGL_UNLOCK();
    vTaskDelay(pdMS_TO_TICKS(2000));

    // ── State machine ────────────────────────────────────────────────────
    app_state_t state    = S_MAIN_MENU;
    int         menu_sel  = 0;
    int         replay_sel = 0;

    LVGL_LOCK();
    ui_main_menu(menu_sel);
    LVGL_UNLOCK();

    while (1) {
        keypad_key_t key = keypad_get_key();

        switch (state) {

        case S_MAIN_MENU:
            if (key == KEY_NAV_UP) {
                menu_sel = (menu_sel == 0) ? 2 : menu_sel - 1;
                LVGL_LOCK(); ui_main_menu(menu_sel); LVGL_UNLOCK();
            } else if (key == KEY_NAV_DOWN) {
                menu_sel = (menu_sel == 2) ? 0 : menu_sel + 1;
                LVGL_LOCK(); ui_main_menu(menu_sel); LVGL_UNLOCK();
            } else if (key == KEY_NAV_OK) {
                if (menu_sel == 0) {
                    state = S_RECORD_READY;
                    LVGL_LOCK(); ui_recording_ready(); LVGL_UNLOCK();
                } else if (menu_sel == 1) {
                    if (nvs_ir_count() == 0) {
                        state = S_NO_SIGNALS;
                        LVGL_LOCK(); ui_no_signals(); LVGL_UNLOCK();
                    } else {
                        replay_sel = 0;
                        state = S_REPLAY_LIST;
                        LVGL_LOCK(); ui_replay_list(nvs_ir_count(), replay_sel); LVGL_UNLOCK();
                    }
                } else {
                    state = S_WIPE_CONFIRM;
                    LVGL_LOCK(); ui_wipe_confirm(); LVGL_UNLOCK();
                }
            }
            break;

        case S_RECORD_READY:
            if (key == KEY_NAV_OK) {
                state = S_RECORDING;
                ir_receiver_start();
                LVGL_LOCK(); ui_recording(); LVGL_UNLOCK();
            } else if (key == KEY_NAV_DOWN) {
                state = S_MAIN_MENU;
                LVGL_LOCK(); ui_main_menu(menu_sel); LVGL_UNLOCK();
            }
            break;

        case S_RECORDING: {
            uint16_t len = 0;
            if (ir_take_signal(g_capture_buf, &len) && len > 0) {
                uint8_t slot = nvs_ir_count();
                nvs_ir_save(g_capture_buf, len);
                state = S_RECORD_DONE;
                LVGL_LOCK(); ui_recording_done(slot + 1); LVGL_UNLOCK();
            }
            break;
        }

        case S_RECORD_DONE:
            if (key == KEY_NAV_OK) {
                state = S_MAIN_MENU;
                LVGL_LOCK(); ui_main_menu(menu_sel); LVGL_UNLOCK();
            }
            break;

        case S_REPLAY_LIST:
            if (key == KEY_NAV_UP) {
                int max = nvs_ir_count() - 1;
                replay_sel = (replay_sel == max) ? 0 : replay_sel + 1;
                LVGL_LOCK(); ui_replay_list(nvs_ir_count(), replay_sel); LVGL_UNLOCK();
            } else if (key == KEY_NAV_DOWN) {
                state = S_MAIN_MENU;
                LVGL_LOCK(); ui_main_menu(menu_sel); LVGL_UNLOCK();
            } else if (key == KEY_NAV_OK) {
                state = S_REPLAYING;
                LVGL_LOCK(); ui_replaying(replay_sel); LVGL_UNLOCK();

                uint16_t len = 0;
                if (nvs_ir_load(replay_sel, g_capture_buf, &len) == ESP_OK && len > 0)
                    ir_signal_send(g_capture_buf, len);

                state = S_REPLAY_DONE;
                LVGL_LOCK(); ui_replay_done(); LVGL_UNLOCK();
            }
            break;

        case S_REPLAY_DONE:
            if (key == KEY_NAV_OK) {
                // Resend the same signal without going back to the list
                uint16_t len = 0;
                LVGL_LOCK(); ui_replaying(replay_sel); LVGL_UNLOCK();
                if (nvs_ir_load(replay_sel, g_capture_buf, &len) == ESP_OK && len > 0)
                    ir_signal_send(g_capture_buf, len);
                LVGL_LOCK(); ui_replay_done(); LVGL_UNLOCK();
            } else if (key == KEY_NAV_DOWN) {
                state = S_REPLAY_LIST;
                LVGL_LOCK(); ui_replay_list(nvs_ir_count(), replay_sel); LVGL_UNLOCK();
            }
            break;

        case S_WIPE_CONFIRM:
            if (key == KEY_NAV_OK) {
                nvs_ir_wipe();
                state = S_WIPE_DONE;
                LVGL_LOCK(); ui_wipe_done(); LVGL_UNLOCK();
            } else if (key == KEY_NAV_DOWN) {
                state = S_MAIN_MENU;
                LVGL_LOCK(); ui_main_menu(menu_sel); LVGL_UNLOCK();
            }
            break;

        case S_WIPE_DONE:
            if (key == KEY_NAV_OK) {
                menu_sel = 0;
                state = S_MAIN_MENU;
                LVGL_LOCK(); ui_main_menu(menu_sel); LVGL_UNLOCK();
            }
            break;

        case S_NO_SIGNALS:
            if (key == KEY_NAV_OK) {
                state = S_MAIN_MENU;
                LVGL_LOCK(); ui_main_menu(menu_sel); LVGL_UNLOCK();
            }
            break;

        default:
            break;
        }

        vTaskDelay(pdMS_TO_TICKS(50));
    }
}
