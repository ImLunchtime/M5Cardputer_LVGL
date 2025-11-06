// Basic LVGL template for M5Cardputer + LVGL keyboard input
#include <M5Cardputer.h>
#include <lvgl.h>
#include <vector>

// Declare LVGL image descriptor from testimg.c
LV_IMG_DECLARE(testimg);

// LVGL keyboard input device and group
static lv_indev_t *kb_indev = nullptr;
static lv_group_t *kb_group = nullptr;
static std::vector<uint16_t> key_queue;     // queued key events for LVGL
static uint16_t current_key = 0;            // key currently emitted
static bool emit_release_next = false;      // after PRESSED, emit RELEASED

// LVGL keypad read callback (see LVGL indev docs)
static void keyboard_read(lv_indev_drv_t * drv, lv_indev_data_t * data) {
    (void)drv;

    if (emit_release_next) {
        data->key = current_key;
        data->state = LV_INDEV_STATE_RELEASED;
        emit_release_next = false;
        return;
    }

    if (!key_queue.empty()) {
        current_key = key_queue.front();
        key_queue.erase(key_queue.begin());
        data->key = current_key;
        data->state = LV_INDEV_STATE_PRESSED;
        emit_release_next = true;
    } else {
        data->state = LV_INDEV_STATE_RELEASED;
    }
}

// LVGL setup for display and tick handling
void lvgl_setup() {
    lv_init();

    static lv_disp_draw_buf_t draw_buf;
    static lv_color_t buf1[240 * 5];
    static lv_color_t buf2[240 * 5];
    lv_disp_draw_buf_init(&draw_buf, buf1, buf2, 240 * 5);

    static lv_disp_drv_t disp_drv;
    lv_disp_drv_init(&disp_drv);
    disp_drv.flush_cb = [](lv_disp_drv_t *disp_drv, const lv_area_t *area, lv_color_t *color_p) {
        uint32_t w = area->x2 - area->x1 + 1;
        uint32_t h = area->y2 - area->y1 + 1;
        M5.Display.startWrite();
        M5.Display.setAddrWindow(area->x1, area->y1, w, h);
        M5.Display.pushPixels((uint16_t *)&color_p->full, w * h, true);
        M5.Display.endWrite();
        lv_disp_flush_ready(disp_drv);
    };
    disp_drv.hor_res = 240;
    disp_drv.ver_res = 135;
    disp_drv.draw_buf = &draw_buf;
    lv_disp_drv_register(&disp_drv);
}

void lv_tick_task(void *arg) {
    while (1) {
        lv_tick_inc(10);
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

void lvgl_task(void *arg) {
    while (1) {
        lv_timer_handler();
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

void setup() {
    Serial.begin(115200);
    auto cfg = M5.config();
    cfg.serial_baudrate = 115200;
    M5Cardputer.begin(cfg, true);
    M5Cardputer.Keyboard.begin();
    M5.begin(cfg);

    lvgl_setup();

    // Register LVGL keypad input device and group
    static lv_indev_drv_t indev_drv;
    lv_indev_drv_init(&indev_drv);
    indev_drv.type = LV_INDEV_TYPE_KEYPAD;
    indev_drv.read_cb = keyboard_read;
    kb_indev = lv_indev_drv_register(&indev_drv);

    kb_group = lv_group_create();
    lv_indev_set_group(kb_indev, kb_group);

    // Create a scrollable page container (full screen)
    lv_obj_t * page = lv_obj_create(lv_scr_act());
    lv_obj_set_size(page, 240, 135);
    lv_obj_set_scroll_dir(page, LV_DIR_VER);
    lv_obj_set_flex_flow(page, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(page, 6, 0);
    lv_obj_set_style_pad_row(page, 8, 0);

    // Button at top
    lv_obj_t * label;
    lv_obj_t * btn1 = lv_btn_create(page);

    label = lv_label_create(btn1);
    lv_label_set_text(label, "Button");
    lv_obj_center(label);

    // Add button to keyboard group so Tab can switch focus
    lv_group_add_obj(kb_group, btn1);
    lv_obj_add_flag(btn1, LV_OBJ_FLAG_SCROLL_ON_FOCUS);

    // Create a TextArea to receive keyboard typing
    lv_obj_t * ta = lv_textarea_create(page);
    lv_obj_set_size(ta, 220, 90);
    lv_textarea_set_placeholder_text(ta, "Type here...");
    lv_group_add_obj(kb_group, ta);
    lv_group_focus_obj(ta);
    lv_obj_add_flag(ta, LV_OBJ_FLAG_SCROLL_ON_FOCUS);

    // Create and display LVGL image from testimg.c at bottom of page
    lv_obj_t * img = lv_img_create(page);
    lv_img_set_src(img, &testimg);
    lv_group_add_obj(kb_group, img);
    lv_obj_add_flag(img, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(img, LV_OBJ_FLAG_SCROLL_ON_FOCUS);

    // Create LVGL tasks
    xTaskCreatePinnedToCore(lv_tick_task, "lv_tick_task", 4096, NULL, 1, NULL, 1);
    xTaskCreatePinnedToCore(lvgl_task, "lvgl_task", 8192, NULL, 1, NULL, 1);
}

void loop() {
    M5Cardputer.update();

    // Collect hardware keyboard events and translate to LVGL keys
    if (M5Cardputer.Keyboard.isChange()) {
        Keyboard_Class::KeysState status = M5Cardputer.Keyboard.keysState();
        if (M5Cardputer.Keyboard.isPressed()) {
            // Special keys
            if (status.enter) key_queue.push_back(LV_KEY_ENTER);
            if (status.del)   key_queue.push_back(LV_KEY_BACKSPACE);

            // Tab and Shift+Tab for focus navigation
            if (M5Cardputer.Keyboard.isKeyPressed(KEY_TAB)) {
                if (status.shift) key_queue.push_back(LV_KEY_PREV);
                else              key_queue.push_back(LV_KEY_NEXT);
            }

            // Map Fn+; . , / to navigation (Up/Down/Left/Right). Others are ASCII.
            for (auto c : status.word) {
                if (status.fn) {
                    if (c == ';')       key_queue.push_back(LV_KEY_UP);
                    else if (c == '.')  key_queue.push_back(LV_KEY_DOWN);
                    else if (c == ',')  key_queue.push_back(LV_KEY_LEFT);
                    else if (c == '/')  key_queue.push_back(LV_KEY_RIGHT);
                    else                 key_queue.push_back(static_cast<uint8_t>(c));
                } else {
                    key_queue.push_back(static_cast<uint8_t>(c));
                }
            }
        }
    }
    delay(5);
    yield();
}
