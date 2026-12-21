#include <pebble.h>
#include <ctype.h>

static Window *s_main_window;
static Layer *s_canvas_layer;
static TextLayer *s_info_layer;
static AppTimer *s_timer = NULL;

#define DELTA_MS 250 

// JS側のキーと完全に一致させるための定義
#define KEY_WEATHER MESSAGE_KEY_WEATHER_STR
#define KEY_LATITUDE MESSAGE_KEY_LAT_STR
#define KEY_LONGITUDE MESSAGE_KEY_LON_STR
#define REQUEST_UPDATE MESSAGE_KEY_REQUEST_UPDATE

static char s_lat_str[16] = "---";
static char s_lon_str[16] = "---";
static char s_weather_str[32] = "LOADING...";
static char s_min_label[8];
static char s_hr_label[8];
static char s_day_label[8];

static GBitmap *s_bitmap_green, *s_bitmap_red;

// 地形: スマホから届く 2bit パレット画像（0 = 海、1 = 海岸線、2 = 陸、3 = 日なた側の斜面）
static GBitmap *s_map;
static int s_map_w;
static bool s_map_ready;

static void update_info_text() {
    static char s_info_buffer[128];
    snprintf(s_info_buffer, sizeof(s_info_buffer), "LOC: %s, %s\n%s", 
             s_lat_str, s_lon_str, s_weather_str);
    if (s_info_layer) text_layer_set_text(s_info_layer, s_info_buffer);
}

static void update_labels(struct tm *tick_time) {
    snprintf(s_min_label, sizeof(s_min_label), "MIN%02d", tick_time->tm_min);
    snprintf(s_hr_label, sizeof(s_hr_label), "HRS%02d", tick_time->tm_hour);
    
    char dow[4];
    strftime(dow, sizeof(dow), "%a", tick_time);
    for(int i=0; dow[i]; i++) dow[i] = toupper((unsigned char)dow[i]);
    snprintf(s_day_label, sizeof(s_day_label), "%s%02d", dow, tick_time->tm_mday);
}

static GBitmap *create_map_bitmap(int w) {
    GColor *palette = malloc(sizeof(GColor) * 4);
    if (!palette) return NULL;
    // バックライトが消えても見えるよう、海岸線と斜面は明るめの色にする
    palette[0] = GColorOxfordBlue;    // 海・湖
    palette[1] = GColorPictonBlue;    // 海岸線
    palette[2] = GColorBlack;         // 陸
    palette[3] = GColorTiffanyBlue;   // 日なた側の斜面
    GBitmap *bmp = gbitmap_create_blank_with_palette(GSize(w, w), GBitmapFormat2BitPalette, palette, true);
    if (!bmp) free(palette);
    return bmp;
}

// 地形の一部を受け取って画像に書き込む。最後の部分が届いたら表示する
static void receive_map_chunk(int w, int offset, const uint8_t *data, int len) {
    if (w <= 0 || w > 400) return;
    if (!s_map || s_map_w != w) {
        if (s_map) gbitmap_destroy(s_map);
        s_map = create_map_bitmap(w);
        s_map_w = s_map ? w : 0;
        s_map_ready = false;
        if (!s_map) return;
    }
    const int src_stride = (w + 3) / 4;
    const int dst_stride = gbitmap_get_bytes_per_row(s_map);
    uint8_t *dst = gbitmap_get_data(s_map);
    for (int i = 0; i < len; i++) {
        const int pos = offset + i;
        const int row = pos / src_stride;
        if (row >= w) break;
        dst[row * dst_stride + pos % src_stride] = data[i];
    }
    if (offset + len >= src_stride * w) {
        s_map_ready = true;
        if (s_canvas_layer) layer_mark_dirty(s_canvas_layer);
    }
}

static void inbox_received_callback(DictionaryIterator *iterator, void *context) {
    Tuple *w_tuple = dict_find(iterator, KEY_WEATHER);
    Tuple *lat_tuple = dict_find(iterator, KEY_LATITUDE);
    Tuple *lon_tuple = dict_find(iterator, KEY_LONGITUDE);
    Tuple *map_w = dict_find(iterator, MESSAGE_KEY_MAP_W);
    Tuple *map_offset = dict_find(iterator, MESSAGE_KEY_MAP_OFFSET);
    Tuple *map_chunk = dict_find(iterator, MESSAGE_KEY_MAP_CHUNK);
    
    if(w_tuple) strncpy(s_weather_str, w_tuple->value->cstring, sizeof(s_weather_str) - 1);
    if(lat_tuple) strncpy(s_lat_str, lat_tuple->value->cstring, sizeof(s_lat_str) - 1);
    if(lon_tuple) strncpy(s_lon_str, lon_tuple->value->cstring, sizeof(s_lon_str) - 1);
    if(map_w && map_offset && map_chunk) {
        receive_map_chunk(map_w->value->int32, map_offset->value->int32,
                          map_chunk->value->data, map_chunk->length);
    }
    
    if(w_tuple || lat_tuple || lon_tuple) update_info_text();
}

static void timer_callback(void *data) {
    s_timer = NULL;
    if (s_canvas_layer) layer_mark_dirty(s_canvas_layer);
    s_timer = app_timer_register(DELTA_MS, timer_callback, NULL);
}

static void draw_rotated_airplane(GContext *ctx, GBitmap *bitmap, GPoint dest_center, int32_t angle) {
    if (!bitmap) return;
    graphics_context_set_compositing_mode(ctx, GCompOpSet);
    GRect bmp_bounds = gbitmap_get_bounds(bitmap);
    GPoint src_center = { bmp_bounds.size.w / 2, bmp_bounds.size.h / 2 };
    graphics_draw_rotated_bitmap(ctx, bitmap, src_center, angle + (TRIG_MAX_ANGLE / 4), dest_center);
}

static void draw_airplane_label_smart(GContext *ctx, GPoint pos, const char *text, int32_t angle) {
    GRect text_bounds;
    GTextAlignment align;

    if (angle < (TRIG_MAX_ANGLE / 2)) {
        text_bounds = GRect(pos.x - 45, pos.y - 10, 40, 20);
        align = GTextAlignmentRight;
    } else {
        text_bounds = GRect(pos.x + 5, pos.y - 10, 40, 20);
        align = GTextAlignmentLeft;
    }

    graphics_context_set_text_color(ctx, GColorWhite);
    graphics_draw_text(ctx, text, fonts_get_system_font(FONT_KEY_GOTHIC_14), text_bounds, GTextOverflowModeWordWrap, align, NULL);
}

static void canvas_update_proc(Layer *layer, GContext *ctx) {
    GRect bounds = layer_get_bounds(layer);
    int radar_radius = bounds.size.w / 2;
    GPoint center = { .x = radar_radius, .y = radar_radius }; 

    time_t t;
    uint16_t ms;
    time_ms(&t, &ms);
    struct tm *tick_time = localtime(&t);

    // 0. 地形（現在地が中心）
    if (s_map && s_map_ready) {
        graphics_context_set_compositing_mode(ctx, GCompOpAssign);
        graphics_draw_bitmap_in_rect(ctx, s_map, GRect(0, 0, s_map_w, s_map_w));
    }

    // 1. バッテリー連動グリッドとサークル
    BatteryChargeState battery = battery_state_service_peek();
    GColor color = GColorDarkGreen;
    if (battery.charge_percent < 10) color = GColorRed;
    else if (battery.charge_percent < 30) color = GColorYellow;
    
    graphics_context_set_stroke_color(ctx, GColorDarkCandyAppleRed);
    graphics_context_set_stroke_width(ctx, 1);
    for(int i = 0; i <= 8; i++) {
        int pos = (bounds.size.w * i) / 8;
        graphics_draw_line(ctx, GPoint(pos, 0), GPoint(pos, bounds.size.w));
        graphics_draw_line(ctx, GPoint(0, pos), GPoint(bounds.size.w, pos));
    }
    graphics_context_set_stroke_color(ctx, color);
    graphics_context_set_stroke_width(ctx, 2);
    for(int i = 1; i <= 4; i++) graphics_draw_circle(ctx, center, (radar_radius / 4) * i);

    // 2. スキャンライン
    uint32_t total_ms = (tick_time->tm_sec * 1000) + ms;
    int32_t sec_angle = (TRIG_MAX_ANGLE * total_ms) / 60000;
    for(int i = 0; i < 6; i++) {
        graphics_context_set_fill_color(ctx, GColorFromRGB(0, 255 - (i * 30), 0));
        graphics_fill_radial(ctx, bounds, GOvalScaleModeFitCircle, radar_radius, 
                             sec_angle - (TRIG_MAX_ANGLE * 20 / 360 * (i + 1) / 6), 
                             sec_angle - (TRIG_MAX_ANGLE * 20 / 360 * i / 6));
    }
  
    // 3. 時飛行機 (一番内側: 1/4 〜 2/4 の間)
    int32_t hr_angle = TRIG_MAX_ANGLE * (((tick_time->tm_hour % 12) * 60) + tick_time->tm_min) / (12 * 60);
    int32_t hr_rad = radar_radius * 3 / 8;
    GPoint hr_pos = {
        .x = (int16_t)(sin_lookup(hr_angle) * hr_rad / TRIG_MAX_RATIO) + center.x,
        .y = (int16_t)(-cos_lookup(hr_angle) * hr_rad / TRIG_MAX_RATIO) + center.y,
    };
    draw_rotated_airplane(ctx, s_bitmap_red, hr_pos, hr_angle);
    draw_airplane_label_smart(ctx, hr_pos, s_hr_label, hr_angle);

    // 4. 分飛行機 (2番目: 2/4 〜 3/4 の間)
    int32_t min_angle = TRIG_MAX_ANGLE * tick_time->tm_min / 60;
    int32_t min_rad = radar_radius * 5 / 8;
    GPoint min_pos = {
        .x = (int16_t)(sin_lookup(min_angle) * min_rad / TRIG_MAX_RATIO) + center.x,
        .y = (int16_t)(-cos_lookup(min_angle) * min_rad / TRIG_MAX_RATIO) + center.y,
    };
    draw_rotated_airplane(ctx, s_bitmap_green, min_pos, min_angle);
    draw_airplane_label_smart(ctx, min_pos, s_min_label, min_angle);

    // 5. 日付飛行機 (一番外側: 3/4 〜 4/4、45分位置〜15分位置)
    int32_t day_start_angle = TRIG_MAX_ANGLE * 3 / 4; // 270度
    int32_t day_angle = (day_start_angle + (TRIG_MAX_ANGLE / 2 * (tick_time->tm_mday - 1) / 30)) % TRIG_MAX_ANGLE;
    int32_t day_rad = radar_radius * 7 / 8;
    GPoint day_pos = {
        .x = (int16_t)(sin_lookup(day_angle) * day_rad / TRIG_MAX_RATIO) + center.x,
        .y = (int16_t)(-cos_lookup(day_angle) * day_rad / TRIG_MAX_RATIO) + center.y,
    };
    draw_rotated_airplane(ctx, s_bitmap_green, day_pos, day_angle);
    draw_airplane_label_smart(ctx, day_pos, s_day_label, day_angle);
}

static void tick_handler(struct tm *tick_time, TimeUnits units_changed) {
    // 時間が進むごとにラベルの文字を更新する
    update_labels(tick_time);
    
    // 画面の再描画（主にテキスト用。描画自体はtimer_callbackでも行われます）
    if (s_canvas_layer) layer_mark_dirty(s_canvas_layer);

    // 毎時0分0秒になったら、スマホ(JS)へ天気と地形の更新をリクエストする
    if (tick_time->tm_min == 0 && tick_time->tm_sec == 0) {
        DictionaryIterator *iter;
        if (app_message_outbox_begin(&iter) == APP_MSG_OK) {
            dict_write_uint8(iter, REQUEST_UPDATE, 1);
            app_message_outbox_send();
            APP_LOG(APP_LOG_LEVEL_INFO, "Sent hourly update request to phone.");
        }
    }
}

static void battery_handler(BatteryChargeState state) {
    if (s_canvas_layer) layer_mark_dirty(s_canvas_layer);
}

static void main_window_load(Window *window) {
    Layer *window_layer = window_get_root_layer(window);
    GRect bounds = layer_get_bounds(window_layer);
    window_set_background_color(window, GColorBlack);

    s_bitmap_green = gbitmap_create_with_resource(RESOURCE_ID_IMAGE_GREEN);
    s_bitmap_red = gbitmap_create_with_resource(RESOURCE_ID_IMAGE_RED);

    s_canvas_layer = layer_create(GRect(0, 0, bounds.size.w, bounds.size.w));
    layer_set_update_proc(s_canvas_layer, canvas_update_proc);
    layer_add_child(window_layer, s_canvas_layer);

    int text_h = (bounds.size.h > 200) ? 56 : 44;
    s_info_layer = text_layer_create(GRect(0, bounds.size.h - text_h - 4, bounds.size.w, text_h));
    text_layer_set_background_color(s_info_layer, GColorClear);
    text_layer_set_text_color(s_info_layer, GColorWhite);
    text_layer_set_font(s_info_layer, fonts_get_system_font((bounds.size.h > 200) ? FONT_KEY_GOTHIC_24_BOLD : FONT_KEY_GOTHIC_18_BOLD));
    text_layer_set_text_alignment(s_info_layer, GTextAlignmentCenter);
    layer_add_child(window_layer, text_layer_get_layer(s_info_layer));

    time_t t = time(NULL);
    update_labels(localtime(&t));
    update_info_text();
    if(s_timer) app_timer_cancel(s_timer);
    s_timer = app_timer_register(DELTA_MS, timer_callback, NULL);
}

static void main_window_unload(Window *window) {
    if (s_timer) { app_timer_cancel(s_timer); s_timer = NULL; }
    layer_destroy(s_canvas_layer);
    text_layer_destroy(s_info_layer);
    gbitmap_destroy(s_bitmap_green);
    gbitmap_destroy(s_bitmap_red);
    if (s_map) { gbitmap_destroy(s_map); s_map = NULL; }
}

static void init() {
    s_main_window = window_create();
    window_set_window_handlers(s_main_window, (WindowHandlers) {.load = main_window_load, .unload = main_window_unload});
    window_stack_push(s_main_window, true);
    
    app_message_register_inbox_received(inbox_received_callback);
    // 地形を 1000 バイトずつ受け取るので、受信バッファを大きめにする
    app_message_open(1200, 64);
    
    tick_timer_service_subscribe(SECOND_UNIT, tick_handler);
    battery_state_service_subscribe(battery_handler);
}

static void deinit() {
    battery_state_service_unsubscribe();
    tick_timer_service_unsubscribe();
    window_destroy(s_main_window);
}

int main(void) {
    init();
    app_event_loop();
    deinit();
}
