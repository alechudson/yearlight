#include <pebble.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "assets.h"
#include "yearlight_core.h"

#if defined(PBL_ROUND) && PBL_DISPLAY_WIDTH == 260
  #define MAP_W 260
  #define MAP_H 150
  #define GLOBE_CX 130
  #define GLOBE_CY 78
  #define GLOBE_R 70
  #define CAPTION_Y 192
  #define CAPTION_INSET 36
  #define RULER_Y 216
  #define SOLAR_LABEL_Y 221
  #define SOLAR_INSET 56
  #define SOLAR_LABEL_INSET 56
  #define STAR_X YL_STAR_GABBRO_X
  #define STAR_Y YL_STAR_GABBRO_Y
  #define MAX_LAND_BYTES 2450
  #define BATTERY_STACKED 0
  #define BATTERY_RIGHT 249
  #define BATTERY_TOP 102
  #define BT_X 14
  #define BT_Y 102
  #define TIME_FONT_KEY FONT_KEY_BITHAM_42_BOLD
  #define TIME_TOP_OFFSET 8
  #define TIME_STRIP_Y_OFF 3
  #define TIME_STRIP_H 32
  #define PERIOD_Y_OFF 20
  #define DATE_FONT_KEY FONT_KEY_GOTHIC_18_BOLD
  #define DATE_Y_OFF 3
  #define MOON_SCALE_2X 1
  #define MOON_Y_OFF 3
  #define ICON_Y_OFF 3
  #define ICON_GAP 22
  #define COMPACT_SOLAR_LABELS 0
#elif !defined(PBL_ROUND) && PBL_DISPLAY_WIDTH == 200
  #define MAP_W 200
  #define MAP_H 132
  #define GLOBE_CX 100
  #define GLOBE_CY 66
  #define GLOBE_R 64
  #define CAPTION_Y 174
  #define CAPTION_INSET 9
  #define RULER_Y 200
  #define SOLAR_LABEL_Y 205
  #define SOLAR_INSET 16
  #define SOLAR_LABEL_INSET 16
  #define STAR_X YL_STAR_EMERY_X
  #define STAR_Y YL_STAR_EMERY_Y
  #define MAX_LAND_BYTES 2048
  #define BATTERY_STACKED 0
  #define BATTERY_RIGHT (MAP_W - CAPTION_INSET)
  #define BATTERY_TOP 6
  #define BT_X 9
  #define BT_Y 6
  #define TIME_FONT_KEY FONT_KEY_BITHAM_42_BOLD
  #define TIME_TOP_OFFSET 8
  #define TIME_STRIP_Y_OFF 3
  #define TIME_STRIP_H 32
  #define PERIOD_Y_OFF 20
  #define DATE_FONT_KEY FONT_KEY_GOTHIC_18_BOLD
  #define DATE_Y_OFF 3
  #define MOON_SCALE_2X 1
  #define MOON_Y_OFF 3
  #define ICON_Y_OFF 3
  #define ICON_GAP 22
  #define COMPACT_SOLAR_LABELS 0
#elif defined(PBL_ROUND) && PBL_DISPLAY_WIDTH == 180
  #define MAP_W 180
  #define MAP_H 96
  #define GLOBE_CX 90
  #define GLOBE_CY 50
  #define GLOBE_R 44
  #define CAPTION_Y 125
  #define CAPTION_INSET 20
  #define RULER_Y 145
  #define SOLAR_LABEL_Y 149
  #define SOLAR_INSET 30
  #define SOLAR_LABEL_INSET 36
  #define STAR_X YL_STAR_CHALK_X
  #define STAR_Y YL_STAR_CHALK_Y
  #define MAX_LAND_BYTES 1024
  #define BATTERY_STACKED 1
  #define BATTERY_RIGHT 170
  #define BATTERY_TOP 66
  #define BT_X 14
  #define BT_Y 72
  #define TIME_FONT_KEY FONT_KEY_BITHAM_30_BLACK
  #define TIME_TOP_OFFSET 5
  #define TIME_STRIP_Y_OFF 2
  #define TIME_STRIP_H 25
  #define PERIOD_Y_OFF 13
  #define DATE_FONT_KEY FONT_KEY_GOTHIC_14_BOLD
  #define DATE_Y_OFF 2
  #define MOON_SCALE_2X 0
  #define MOON_Y_OFF 4
  #define ICON_Y_OFF 0
  #define ICON_GAP 19
  #define COMPACT_SOLAR_LABELS 1
#else
  // 144x168 rectangular watches: basalt (Time/Steel), diorite (Pebble 2), flint (Pebble 2 Duo).
  #define MAP_W 144
  #define MAP_H 94
  #define GLOBE_CX 72
  #define GLOBE_CY 47
  #define GLOBE_R 45
  #define CAPTION_Y 125
  #define CAPTION_INSET 4
  #define RULER_Y 146
  #define SOLAR_LABEL_Y 150
  #define SOLAR_INSET 6
  #define SOLAR_LABEL_INSET 4
  #define STAR_X YL_STAR_RECT144_X
  #define STAR_Y YL_STAR_RECT144_Y
  #define MAX_LAND_BYTES 1024
  #define BATTERY_STACKED 1
  #define BATTERY_RIGHT 140
  #define BATTERY_TOP 3
  #define BT_X 4
  #define BT_Y 4
  #define TIME_FONT_KEY FONT_KEY_BITHAM_30_BLACK
  #define TIME_TOP_OFFSET 5
  #define TIME_STRIP_Y_OFF 2
  #define TIME_STRIP_H 25
  #define PERIOD_Y_OFF 13
  #define DATE_FONT_KEY FONT_KEY_GOTHIC_14_BOLD
  #define DATE_Y_OFF 2
  #define MOON_SCALE_2X 0
  #define MOON_Y_OFF 4
  #define ICON_Y_OFF 0
  #define ICON_GAP 19
  #define COMPACT_SOLAR_LABELS 0
#endif

#define CLOCK_H (CAPTION_Y - MAP_H)
#define DIGIT_GAP 1

#define BATTERY_LOW 20
#define BATTERY_BODY_W 13
#define BATTERY_BODY_H 7
#define BATTERY_W (BATTERY_BODY_W + 2)
#define BATTERY_GAP 3
#define BATTERY_STACK_GAP 2
#define BATTERY_DIGIT_H 9
#define PERCENT_W 5
#define PERCENT_H 7
#define BT_ICON_W 8
#define BT_ICON_H 9

#define PERSIST_KEY_THEME 1
#define PERSIST_KEY_WX 2
#define PERSIST_KEY_LAND_META 3
#define PERSIST_KEY_FLAGS 4
#define PERSIST_KEY_LAND_BASE 10

typedef struct {
  GColor sky;
  GColor paper;
  GColor ink;
  GColor muted;
  GColor star;
  GColor season;
  GColor sky_muted;
} YlTheme;

static const char *const DAYS[7] = { "SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT" };
static const char *const MONTHS[12] = {
  "JAN", "FEB", "MAR", "APR", "MAY", "JUN",
  "JUL", "AUG", "SEP", "OCT", "NOV", "DEC"
};

// 5x7 percent sign rendered on the Gothic 14 Bold digits' baseline.
static const uint8_t YL_PERCENT_SIGN[PERCENT_H] = {
  0x19, 0x19, 0x02, 0x04, 0x08, 0x13, 0x13
};

// 8x9 disconnected Bluetooth indicator (5x9 rune + 3x3 'x').
static const uint8_t YL_BT_OFF_ICON[BT_ICON_H] = {
  0x20, 0x30, 0xa8, 0x70, 0x20, 0x75, 0xaa, 0x35, 0x20
};

static YlTheme s_themes[5];
static int s_theme_idx = 0;
static uint32_t s_flags = 0;

static Window *s_window;
static Layer *s_layer;
static GFont s_time_font;
static GFont s_date_font;
static GFont s_small_font;

static YlGlobeGeom s_geom;
static uint8_t s_land_bits[MAX_LAND_BYTES];
static double s_land_lon = 0.0;
static double s_land_lat = 0.0;
static bool s_land_valid = false;
static bool s_land_unsaved = false;

static YlPersistWx s_wx;
static YlPersistWx s_persisted_wx;
static bool s_has_persisted_wx = false;
static bool s_stale = false;
static bool s_default_globe = false;
static bool s_sync_requested = false;
static bool s_force_full = true;

static YlComputedSolarCache s_solar_cache;

// Cached globe draw state.
static int32_t s_g_lon_e4 = 99990000;
static int32_t s_g_lat_e4 = 99990000;
static bool s_g_has_loc = false;
static int32_t s_g_pin_lon_e4 = 99990000;
static int32_t s_g_pin_lat_e4 = 99990000;
static int64_t s_g_step = -1;
static int s_g_stars = -1;
static int s_g_theme = -1;
static bool s_g_show_moon = true;
static int16_t s_g_sun_x = -1;
static int16_t s_g_sun_y = -1;
static int16_t s_g_moon_x = -1;
static int16_t s_g_moon_y = -1;

// Cached battery & BT draw state.
static BatteryChargeState s_battery;
static bool s_bat_valid = false;
static bool s_bat_shown = false;
static int s_bat_percent = -1;
static bool s_bat_charging = false;
static int s_bat_theme = -1;
static int16_t s_bat_clear_x = 0;
static int16_t s_bat_clear_w = 0;
static int16_t s_bat_clear_h = 0;

static bool s_bt_connected = true;
static bool s_bt_valid = false;
static bool s_bt_shown = false;
static int s_bt_theme = -1;

// Cached minute/HUD draw state.
static int s_d_day_key = -1;
static char s_d_date_text[16];
static int s_d_stars = 0;
static int64_t s_d_moon_step = -1;
static int s_d_moon = 0;

static bool s_h_valid = false;
static int16_t s_h_w = 0;
static int16_t s_h_h = 0;
static int s_h_day_key = -1;
static int16_t s_h_temp = 32767;
static bool s_h_has_wx = false;
static bool s_h_stale = false;
static uint8_t s_h_ink = 0;
static int s_h_mood = -2;
static int s_h_moon = -1;
static int16_t s_h_ruler_x = -1;
static uint32_t s_h_rain_hash = 0;
static bool s_h_show_rain = true;
static char s_h_start_text[16];
static char s_h_end_text[16];
static int s_h_time_key = -1;

// Cached solar endpoint label state.
static int s_r_night = -1;
static int64_t s_r_start = -1;
static int64_t s_r_end = -1;
static bool s_r_has_offset = false;
static int32_t s_r_offset = 0;
static int s_r_24h = -1;
static char s_r_start_text[16];
static char s_r_end_text[16];

static AppTimer *s_default_timer = NULL;
static AppTimer *s_sync_timer = NULL;
static AppTimer *s_fail_timer = NULL;
static AppTimer *s_land_save_timer = NULL;

static void init_themes(void) {
#if defined(PBL_COLOR)
  s_themes[0] = (YlTheme){ GColorBlack, GColorWhite, GColorBlack, GColorDarkGray, GColorWhite, GColorCyan, GColorLightGray };
  s_themes[1] = (YlTheme){ GColorBlack, GColorBlack, GColorWhite, GColorLightGray, GColorWhite, GColorCyan, GColorLightGray };
  s_themes[2] = (YlTheme){ GColorWhite, GColorWhite, GColorBlack, GColorDarkGray, GColorBlack, GColorDukeBlue, GColorDarkGray };
  s_themes[3] = (YlTheme){ GColorDarkGray, GColorDarkGray, GColorWhite, GColorWhite, GColorWhite, GColorCyan, GColorLightGray };
  s_themes[4] = (YlTheme){ GColorBlack, GColorDarkGray, GColorWhite, GColorWhite, GColorWhite, GColorCyan, GColorLightGray };
#else
  // 1-bit B&W watches (diorite / flint): Classic, All Black, All White; Gray themes fall back cleanly.
  s_themes[0] = (YlTheme){ GColorBlack, GColorWhite, GColorBlack, GColorBlack, GColorWhite, GColorWhite, GColorWhite };
  s_themes[1] = (YlTheme){ GColorBlack, GColorBlack, GColorWhite, GColorWhite, GColorWhite, GColorWhite, GColorWhite };
  s_themes[2] = (YlTheme){ GColorWhite, GColorWhite, GColorBlack, GColorBlack, GColorBlack, GColorBlack, GColorBlack };
  s_themes[3] = s_themes[1];
  s_themes[4] = s_themes[0];
#endif
}

static int32_t deg_to_e4(double d) {
  return (int32_t)llround(d * 10000.0);
}

static void invalidate_all(void) {
  s_force_full = true;
  s_g_step = -1;
  s_bat_valid = false;
  s_bt_valid = false;
  s_h_valid = false;
  s_h_time_key = -1;
}

static void clear_startup_timers(void) {
  if (s_default_timer) {
    app_timer_cancel(s_default_timer);
    s_default_timer = NULL;
  }
  if (s_sync_timer) {
    app_timer_cancel(s_sync_timer);
    s_sync_timer = NULL;
  }
  if (s_fail_timer) {
    app_timer_cancel(s_fail_timer);
    s_fail_timer = NULL;
  }
}

static bool persist_read_cb(uint32_t key, void *buf, size_t len, void *ctx) {
  (void)ctx;
  return persist_read_data(key, buf, len) == (int)len;
}

static bool persist_write_cb(uint32_t key, const void *buf, size_t len, void *ctx) {
  (void)ctx;
  return persist_write_data(key, buf, len) == (int)len;
}

static bool load_land_cache(double lon, double lat) {
  if (!yl_land_load_chunks(&s_geom, lon, lat, YL_WORLD_MASK_HASH,
                           PERSIST_KEY_LAND_META, PERSIST_KEY_LAND_BASE,
                           persist_read_cb, NULL, s_land_bits))
    return false;
  s_land_lon = lon;
  s_land_lat = lat;
  s_land_valid = true;
  s_land_unsaved = false;
  return true;
}

static void land_save_timer_cb(void *data) {
  (void)data;
  s_land_save_timer = NULL;
  if (!s_land_valid || !s_land_unsaved || !s_wx.has_loc)
    return;
  if (yl_land_save_chunks(&s_geom, s_land_bits, s_land_lon, s_land_lat, YL_WORLD_MASK_HASH,
                          PERSIST_KEY_LAND_META, PERSIST_KEY_LAND_BASE,
                          persist_write_cb, NULL)) {
    s_land_unsaved = false;
  }
}

// Defer flash writes by 1 second after paint so storage I/O never delays first frame.
static void schedule_land_save(void) {
  if (!s_land_valid || !s_land_unsaved || !s_wx.has_loc || s_land_save_timer)
    return;
  s_land_save_timer = app_timer_register(1000, land_save_timer_cb, NULL);
}

static bool compute_land_from_resource(double lon, double lat) {
  uint8_t *mask = malloc(YL_MASK_BYTES);
  if (!mask) {
    memset(s_land_bits, 0, s_geom.land_bytes);
    return false;
  }
  ResHandle rh = resource_get_handle(RESOURCE_ID_WORLD_MASK);
  size_t got = resource_load(rh, mask, YL_MASK_BYTES);
  if (got == YL_MASK_BYTES)
    yl_cache_land(&s_geom, mask, lon, lat, s_land_bits);
  else
    memset(s_land_bits, 0, s_geom.land_bytes);
  free(mask);
  return got == YL_MASK_BYTES;
}

static bool wx_content_equal(const YlPersistWx *a, const YlPersistWx *b) {
  if (a->has_loc != b->has_loc || a->has_weather != b->has_weather ||
      a->lat != b->lat || a->lon != b->lon ||
      a->temp != b->temp || a->code != b->code ||
      a->utc_offset != b->utc_offset || a->solar_count != b->solar_count ||
      a->rain_count != b->rain_count)
    return false;
  uint8_t n_solar = a->solar_count > 4 ? 4 : a->solar_count;
  for (uint8_t i = 0; i < n_solar; i++) {
    if (a->solar_days[i].day != b->solar_days[i].day ||
        a->solar_days[i].sunrise != b->solar_days[i].sunrise ||
        a->solar_days[i].sunset != b->solar_days[i].sunset)
      return false;
  }
  uint8_t n_rain = a->rain_count > YL_MAX_RAIN_SPANS ? YL_MAX_RAIN_SPANS : a->rain_count;
  for (uint8_t i = 0; i < n_rain; i++) {
    if (a->rain_spans[i].start != b->rain_spans[i].start ||
        a->rain_spans[i].end != b->rain_spans[i].end)
      return false;
  }
  return true;
}

static uint32_t rain_signature(const YlPersistWx *wx) {
  uint8_t n = wx->rain_count > YL_MAX_RAIN_SPANS ? YL_MAX_RAIN_SPANS : wx->rain_count;
  uint32_t h = yl_fnv1a(2166136261u, &n, sizeof(n));
  if (n > 0)
    h = yl_fnv1a(h, (const uint8_t *)wx->rain_spans, n * sizeof(YlRainSpan));
  return h;
}

static void save_wx_persist(void) {
  if (!s_wx.has_weather)
    return;
  if (s_has_persisted_wx && wx_content_equal(&s_wx, &s_persisted_wx) &&
      (s_wx.updated_at - s_persisted_wx.updated_at) < 3600)
    return;
  if (persist_write_data(PERSIST_KEY_WX, &s_wx, sizeof(s_wx)) == (int)sizeof(s_wx)) {
    s_persisted_wx = s_wx;
    s_has_persisted_wx = true;
  }
}

static bool send_cmd(int32_t cmd) {
  if (!connection_service_peek_pebble_app_connection())
    return false;
  DictionaryIterator *iter = NULL;
  if (app_message_outbox_begin(&iter) != APP_MSG_OK || !iter)
    return false;
  dict_write_int32(iter, MESSAGE_KEY_CMD, cmd);
  return app_message_outbox_send() == APP_MSG_OK;
}

static void request_sync_if_cold(void) {
  if (s_wx.has_loc || s_sync_requested)
    return;
  if (send_cmd(2))
    s_sync_requested = true;
}

// Fast direct framebuffer rectangle fill for sky, globe, stars, sun, moon, and pin.
#if defined(PBL_COLOR)
static inline void fb_fill_rect(GBitmap *fb, int16_t x, int16_t y, int16_t w, int16_t h, GColor color) {
  if (w <= 0 || h <= 0)
    return;
  int16_t y0 = y < 0 ? 0 : y;
  int16_t y1 = y + h;
  if (y1 > MAP_H) y1 = MAP_H;
  uint8_t c = color.argb;
  for (int16_t row = y0; row < y1; row++) {
    GBitmapDataRowInfo info = gbitmap_get_data_row_info(fb, row);
    int16_t rx0 = x > info.min_x ? x : info.min_x;
    int16_t rx1 = (x + w - 1) < info.max_x ? (x + w - 1) : info.max_x;
    if (rx0 <= rx1)
      memset(info.data + rx0, c, (size_t)(rx1 - rx0 + 1));
  }
}
#else
static inline void fb_set_px_bw(uint8_t *row_data, int16_t x, bool white) {
  if (white)
    row_data[x >> 3] |= (uint8_t)(1u << (x & 7));
  else
    row_data[x >> 3] &= (uint8_t)~(1u << (x & 7));
}

static inline void fb_fill_rect(GBitmap *fb, int16_t x, int16_t y, int16_t w, int16_t h, GColor color) {
  if (w <= 0 || h <= 0)
    return;
  int16_t y0 = y < 0 ? 0 : y;
  int16_t y1 = y + h;
  if (y1 > MAP_H) y1 = MAP_H;
  bool white = gcolor_equal(color, GColorWhite);
  for (int16_t row = y0; row < y1; row++) {
    GBitmapDataRowInfo info = gbitmap_get_data_row_info(fb, row);
    int16_t rx0 = x > info.min_x ? x : info.min_x;
    int16_t rx1 = (x + w - 1) < info.max_x ? (x + w - 1) : info.max_x;
    for (int16_t px = rx0; px <= rx1; px++)
      fb_set_px_bw(info.data, px, white);
  }
}
#endif

static void fb_draw_globe_span(GBitmap *fb, int16_t y, int32_t row, int16_t x_from, int16_t x_to,
                               uint8_t night, const GColor globe_colors[4]) {
#if defined(PBL_COLOR)
  int16_t run_x = x_from;
  int8_t run_land = -1;
  for (int16_t x = x_from; x < x_to; x++) {
    int32_t i = row + (x - s_geom.x0);
    int8_t land = (s_land_bits[i >> 3] >> (i & 7)) & 1;
    if (land == run_land)
      continue;
    if (run_land >= 0)
      fb_fill_rect(fb, run_x, y, x - run_x, 1, globe_colors[night + (run_land << 1)]);
    run_x = x;
    run_land = land;
  }
  if (run_land >= 0)
    fb_fill_rect(fb, run_x, y, x_to - run_x, 1, globe_colors[night + (run_land << 1)]);
#else
  (void)globe_colors;
  if (y < 0 || y >= MAP_H)
    return;
  GBitmapDataRowInfo info = gbitmap_get_data_row_info(fb, y);
  int16_t rx0 = x_from > info.min_x ? x_from : info.min_x;
  int16_t rx1 = (x_to - 1) < info.max_x ? (x_to - 1) : info.max_x;
  for (int16_t x = rx0; x <= rx1; x++) {
    int32_t i = row + (x - s_geom.x0);
    int8_t land = (s_land_bits[i >> 3] >> (i & 7)) & 1;
    bool white;
    if (!night)
      white = land ? true : (((x ^ y) & 1) == 0);
    else
      white = land ? (((x & 1) == 0) && ((y & 1) == 0)) : false;
    fb_set_px_bw(info.data, x, white);
  }
#endif
}

static void ensure_land_ready(double orig_lon, double orig_lat) {
  if (s_land_valid && s_land_lon == orig_lon && s_land_lat == orig_lat)
    return;
  if (load_land_cache(orig_lon, orig_lat))
    return;
  if (compute_land_from_resource(orig_lon, orig_lat)) {
    s_land_lon = orig_lon;
    s_land_lat = orig_lat;
    s_land_valid = true;
    s_land_unsaved = true;
  } else {
    s_land_valid = false;
    s_land_unsaved = false;
  }
}

static void fb_draw_map(GBitmap *fb, const YlSun *sun, double orig_lat, double orig_lon) {
  double lon0 = orig_lon * (YL_PI / 180.0);
  double lat0 = orig_lat * (YL_PI / 180.0);
  double sin_lat0 = sin(lat0);
  double cos_lat0 = cos(lat0);
  YlSunFrame sf;
  yl_sun_frame_init(sun, lon0, sin_lat0, cos_lat0, &sf);
#if defined(PBL_COLOR)
  const GColor globe_colors[4] = {
    GColorBlue, GColorOxfordBlue, GColorGreen, GColorDarkGreen
  };
#else
  const GColor globe_colors[4] = {
    GColorWhite, GColorBlack, GColorWhite, GColorBlack
  };
#endif
  for (int16_t y = s_geom.y0; y < s_geom.y1; y++) {
    YlScanline sl = yl_scanline_terminator(&s_geom, &sf, y);
    if (!sl.valid)
      continue;
    int32_t row = (int32_t)(y - s_geom.y0) * s_geom.sample_w;
    fb_draw_globe_span(fb, y, row, sl.x_min, sl.c0, sl.n0, globe_colors);
    if (sl.c0 < sl.x_max)
      fb_draw_globe_span(fb, y, row, sl.c0, sl.c1, 1 - sl.n0, globe_colors);
    if (sl.c1 < sl.x_max)
      fb_draw_globe_span(fb, y, row, sl.c1, sl.x_max, sl.n0, globe_colors);
  }
}

static void fb_draw_star(GBitmap *fb, int i, GColor color) {
  int16_t x = STAR_X[i];
  int16_t y = STAR_Y[i];
  uint8_t shape = YL_STAR_SHAPE[i];
  if (shape == 0) {
    fb_fill_rect(fb, x, y, 1, 1, color);
  } else if (shape == 1) {
    fb_fill_rect(fb, x, y, 2, 1, color);
  } else if (shape == 2) {
    fb_fill_rect(fb, x - 1, y, 3, 1, color);
    fb_fill_rect(fb, x, y - 1, 1, 3, color);
  } else {
    fb_fill_rect(fb, x - 1, y - 1, 3, 3, color);
  }
}

static void ctx_draw_star(GContext *ctx, int i, GColor color) {
  int16_t x = STAR_X[i];
  int16_t y = STAR_Y[i];
  uint8_t shape = YL_STAR_SHAPE[i];
  graphics_context_set_fill_color(ctx, color);
  if (shape == 0) {
    graphics_fill_rect(ctx, GRect(x, y, 1, 1), 0, GCornerNone);
  } else if (shape == 1) {
    graphics_fill_rect(ctx, GRect(x, y, 2, 1), 0, GCornerNone);
  } else if (shape == 2) {
    graphics_fill_rect(ctx, GRect(x - 1, y, 3, 1), 0, GCornerNone);
    graphics_fill_rect(ctx, GRect(x, y - 1, 1, 3), 0, GCornerNone);
  } else {
    graphics_fill_rect(ctx, GRect(x - 1, y - 1, 3, 3), 0, GCornerNone);
  }
}

static void fb_draw_year_stars(GBitmap *fb, int year, int n, const YlTheme *th) {
  int leap = yl_is_leap_year(year) ? 1 : 0;
  int s0 = 78 + leap;
  int s1 = 171 + leap;
  int s2 = 264 + leap;
  int s3 = 354 + leap;
  for (int i = 0; i < n; i++) {
    bool season = (i == s0 || i == s1 || i == s2 || i == s3);
    fb_draw_star(fb, i, season ? th->season : th->star);
  }
  if (s0 >= n) fb_draw_star(fb, s0, th->season);
  if (s1 >= n) fb_draw_star(fb, s1, th->season);
  if (s2 >= n) fb_draw_star(fb, s2, th->season);
  if (s3 >= n) fb_draw_star(fb, s3, th->season);
}

static void ctx_restore_stars_in_rect(GContext *ctx, int year, int n, const YlTheme *th,
                                      int16_t rx, int16_t ry, int16_t rw, int16_t rh) {
  int16_t rx1 = rx + rw;
  int16_t ry1 = ry + rh;
  int leap = yl_is_leap_year(year) ? 1 : 0;
  int s0 = 78 + leap;
  int s1 = 171 + leap;
  int s2 = 264 + leap;
  int s3 = 354 + leap;
  for (int i = 0; i < YL_STAR_N; i++) {
    bool season = (i == s0 || i == s1 || i == s2 || i == s3);
    if (i >= n && !season)
      continue;
    int16_t x = STAR_X[i];
    int16_t y = STAR_Y[i];
    if (x + 1 >= rx && x - 1 < rx1 && y + 1 >= ry && y - 1 < ry1)
      ctx_draw_star(ctx, i, season ? th->season : th->star);
  }
}

static void fb_draw_sun_mark(GBitmap *fb, int16_t x, int16_t y) {
  GColor core = PBL_IF_COLOR_ELSE(GColorYellow, GColorWhite);
  fb_fill_rect(fb, x - 4, y - 1, 9, 3, GColorBlack);
  fb_fill_rect(fb, x - 1, y - 4, 3, 9, GColorBlack);
  fb_fill_rect(fb, x - 3, y, 7, 1, core);
  fb_fill_rect(fb, x, y - 3, 1, 7, core);
  fb_fill_rect(fb, x - 1, y - 1, 3, 3, core);
  fb_fill_rect(fb, x - 3, y - 3, 1, 1, core);
  fb_fill_rect(fb, x + 3, y - 3, 1, 1, core);
  fb_fill_rect(fb, x - 3, y + 3, 1, 1, core);
  fb_fill_rect(fb, x + 3, y + 3, 1, 1, core);
  fb_fill_rect(fb, x - 2, y - 2, 1, 1, core);
  fb_fill_rect(fb, x + 2, y - 2, 1, 1, core);
  fb_fill_rect(fb, x - 2, y + 2, 1, 1, core);
  fb_fill_rect(fb, x + 2, y + 2, 1, 1, core);
}

// A small pale disc with a dark rim, distinct from the white-cored location pin.
static void fb_draw_moon_mark(GBitmap *fb, int16_t x, int16_t y) {
  GColor fill = PBL_IF_COLOR_ELSE(GColorLightGray, GColorWhite);
  fb_fill_rect(fb, x - 3, y - 2, 7, 5, GColorBlack);
  fb_fill_rect(fb, x - 2, y - 3, 5, 7, GColorBlack);
  fb_fill_rect(fb, x - 2, y - 1, 5, 3, fill);
  fb_fill_rect(fb, x - 1, y - 2, 3, 5, fill);
#if defined(PBL_BW)
  // Crescent cutout so the Moon reads apart from the square location pin on 1-bit B&W.
  fb_fill_rect(fb, x + 1, y - 1, 1, 3, GColorBlack);
#endif
}

static void fb_draw_location_pin(GBitmap *fb, int16_t x, int16_t y) {
  fb_fill_rect(fb, x - 2, y - 1, 5, 3, GColorBlack);
  fb_fill_rect(fb, x - 1, y - 2, 3, 5, GColorBlack);
  fb_fill_rect(fb, x - 1, y - 1, 3, 3, GColorWhite);
}

static int16_t text_width(const char *s, GFont font) {
  return graphics_text_layout_get_content_size(
    s, font, GRect(0, 0, MAP_W, 60), GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft).w;
}

static bool is_digit_char(char c) {
  return c >= '0' && c <= '9';
}

static int16_t tracked_width(const char *text, GFont font) {
  int16_t width = text_width(text, font);
  size_t len = strlen(text);
  for (size_t i = 1; i < len; i++) {
    if (is_digit_char(text[i - 1]) && is_digit_char(text[i]))
      width += DIGIT_GAP;
  }
  return width;
}

static void draw_tracked(GContext *ctx, const char *text, GFont font, GColor color, int16_t x, int16_t y) {
  graphics_context_set_text_color(ctx, color);
  size_t len = strlen(text);
  size_t start = 0;
  char part[24];
  for (size_t i = 1; i <= len; i++) {
    if (i < len && !(is_digit_char(text[i - 1]) && is_digit_char(text[i])))
      continue;
    size_t n = i - start;
    if (n >= sizeof(part)) n = sizeof(part) - 1;
    memcpy(part, text + start, n);
    part[n] = '\0';
    graphics_draw_text(ctx, part, font, GRect(x, y, MAP_W, 30),
                       GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, NULL);
    x += text_width(part, font) + DIGIT_GAP;
    start = i;
  }
}

static void draw_bit_rows_u16(GContext *ctx, const uint16_t *rows, int offset, int count,
                              int16_t x, int16_t y, GColor color) {
  graphics_context_set_fill_color(ctx, color);
  for (int row = 0; row < count; row++) {
    uint16_t bits = rows[offset + row];
    if (!bits) continue;
    int col = 0;
    while (col < 16) {
      if (!(bits & (0x8000u >> col))) { col++; continue; }
      int start = col;
      while (col < 16 && (bits & (0x8000u >> col))) col++;
      graphics_fill_rect(ctx, GRect(x + start, y + row, col - start, 1), 0, GCornerNone);
    }
  }
}

static void draw_bit_rows_u8_1x(GContext *ctx, const uint8_t *rows, int count, int width,
                                int16_t x, int16_t y, GColor color) {
  graphics_context_set_fill_color(ctx, color);
  uint8_t msb = (uint8_t)(1u << (width - 1));
  for (int row = 0; row < count; row++) {
    uint8_t bits = rows[row];
    if (!bits) continue;
    int col = 0;
    while (col < width) {
      if (!(bits & (msb >> col))) { col++; continue; }
      int start = col;
      while (col < width && (bits & (msb >> col))) col++;
      graphics_fill_rect(ctx, GRect(x + start, y + row, col - start, 1), 0, GCornerNone);
    }
  }
}

#if MOON_SCALE_2X
static void draw_bit_rows_u8_2x(GContext *ctx, const uint8_t *rows, int offset, int count,
                                int16_t x, int16_t y, GColor color) {
  graphics_context_set_fill_color(ctx, color);
  for (int row = 0; row < count; row++) {
    uint8_t bits = rows[offset + row];
    if (!bits) continue;
    int col = 0;
    while (col < 7) {
      if (!(bits & (0x40u >> col))) { col++; continue; }
      int start = col;
      while (col < 7 && (bits & (0x40u >> col))) col++;
      graphics_fill_rect(ctx, GRect(x + start * 2, y + row * 2, (col - start) * 2, 2), 0, GCornerNone);
    }
  }
}
#endif

static void draw_battery_glyph(GContext *ctx, int16_t x, int16_t y, int percent,
                               GColor ink, GColor level) {
  graphics_context_set_fill_color(ctx, ink);
  graphics_fill_rect(ctx, GRect(x, y, BATTERY_BODY_W, 1), 0, GCornerNone);
  graphics_fill_rect(ctx, GRect(x, y + BATTERY_BODY_H - 1, BATTERY_BODY_W, 1), 0, GCornerNone);
  graphics_fill_rect(ctx, GRect(x, y + 1, 1, BATTERY_BODY_H - 2), 0, GCornerNone);
  graphics_fill_rect(ctx, GRect(x + BATTERY_BODY_W - 1, y + 1, 1, BATTERY_BODY_H - 2), 0, GCornerNone);
  graphics_fill_rect(ctx, GRect(x + BATTERY_BODY_W, y + 2, 2, BATTERY_BODY_H - 4), 0, GCornerNone);
  int level_w = yl_battery_fill_width(percent, BATTERY_BODY_W - 4);
  if (level_w > 0) {
    graphics_context_set_fill_color(ctx, level);
    graphics_fill_rect(ctx, GRect(x + 2, y + 2, level_w, BATTERY_BODY_H - 4), 0, GCornerNone);
  }
}

static bool should_show_battery(int percent, bool charging) {
  uint32_t mode = s_flags & YL_FLAG_BAT_MASK;
  if (mode == YL_FLAG_BAT_OFF)
    return false;
  if (mode == YL_FLAG_BAT_LOW_ONLY)
    return charging || percent <= BATTERY_LOW;
  return true;
}

static void draw_battery(GContext *ctx, const YlTheme *th, int percent, bool charging,
                         bool show, bool restore_uncovered_stars, int year, int stars) {
  int16_t clear_y = (int16_t)(BATTERY_TOP - 1);
  if (!show) {
    if (restore_uncovered_stars && s_bat_valid && s_bat_shown && s_bat_clear_w > 0) {
      graphics_context_set_fill_color(ctx, th->sky);
      graphics_fill_rect(ctx, GRect(s_bat_clear_x, clear_y, s_bat_clear_w, s_bat_clear_h), 0, GCornerNone);
      ctx_restore_stars_in_rect(ctx, year, stars, th, s_bat_clear_x, clear_y, s_bat_clear_w, s_bat_clear_h);
    }
    s_bat_valid = true;
    s_bat_shown = false;
    s_bat_percent = percent;
    s_bat_charging = charging;
    s_bat_theme = s_theme_idx;
    s_bat_clear_w = 0;
    return;
  }

  bool low = (percent <= BATTERY_LOW && !charging);
  GColor ink = low ? th->star : th->sky_muted;
  GColor level = charging ? th->season : ink;

  char digits[4];
  snprintf(digits, sizeof(digits), "%d", percent);
  int16_t digits_w = tracked_width(digits, s_small_font);
  int16_t text_w = (int16_t)(digits_w + 1 + PERCENT_W);

#if BATTERY_STACKED
  int16_t width = text_w > BATTERY_W ? text_w : BATTERY_W;
  int16_t total_h = (int16_t)(BATTERY_BODY_H + BATTERY_STACK_GAP + BATTERY_DIGIT_H);
  int16_t left = (int16_t)(BATTERY_RIGHT - width);
  int16_t glyph_x = (int16_t)(left + (width - BATTERY_W) / 2);
  int16_t glyph_y = BATTERY_TOP;
  int16_t digits_x = (int16_t)(left + (width - text_w) / 2);
  int16_t digits_top = (int16_t)(BATTERY_TOP + BATTERY_BODY_H + BATTERY_STACK_GAP);
#else
  int16_t width = (int16_t)(BATTERY_W + BATTERY_GAP + text_w);
  int16_t total_h = BATTERY_DIGIT_H;
  int16_t left = (int16_t)(BATTERY_RIGHT - width);
  int16_t glyph_x = left;
  int16_t glyph_y = (int16_t)(BATTERY_TOP + (BATTERY_DIGIT_H - BATTERY_BODY_H) / 2);
  int16_t digits_x = (int16_t)(left + BATTERY_W + BATTERY_GAP);
  int16_t digits_top = BATTERY_TOP;
#endif

  int16_t clear_x = (int16_t)(left - 1);
  int16_t clear_w = (int16_t)(width + 3);
  int16_t clear_h = (int16_t)(total_h + 2);

  if (restore_uncovered_stars && s_bat_valid && s_bat_shown && s_bat_clear_x < clear_x) {
    int16_t strip_w = (int16_t)(clear_x - s_bat_clear_x);
    graphics_context_set_fill_color(ctx, th->sky);
    graphics_fill_rect(ctx, GRect(s_bat_clear_x, clear_y, strip_w, clear_h), 0, GCornerNone);
    ctx_restore_stars_in_rect(ctx, year, stars, th, s_bat_clear_x, clear_y, strip_w, clear_h);
  }

  graphics_context_set_fill_color(ctx, th->sky);
  graphics_fill_rect(ctx, GRect(clear_x, clear_y, clear_w, clear_h), 0, GCornerNone);
  draw_battery_glyph(ctx, glyph_x, glyph_y, percent, ink, level);
  // Gothic 14 Bold digits start 5 px below the GRect top passed to graphics_draw_text.
  draw_tracked(ctx, digits, s_small_font, ink, digits_x, (int16_t)(digits_top - 5));
  draw_bit_rows_u8_1x(ctx, YL_PERCENT_SIGN, PERCENT_H, PERCENT_W,
                      (int16_t)(digits_x + digits_w + 1),
                      (int16_t)(digits_top + BATTERY_DIGIT_H - PERCENT_H), ink);

  s_bat_valid = true;
  s_bat_shown = true;
  s_bat_percent = percent;
  s_bat_charging = charging;
  s_bat_theme = s_theme_idx;
  s_bat_clear_x = clear_x;
  s_bat_clear_w = clear_w;
  s_bat_clear_h = clear_h;
}

static void draw_bt_indicator(GContext *ctx, const YlTheme *th, bool show,
                              bool restore_stars, int year, int stars) {
  int16_t clear_x = (int16_t)(BT_X - 2);
  int16_t clear_y = (int16_t)(BT_Y - 2);
  int16_t clear_w = (int16_t)(BT_ICON_W + 4);
  int16_t clear_h = (int16_t)(BT_ICON_H + 4);

  if (!show) {
    if (restore_stars && s_bt_valid && s_bt_shown) {
      graphics_context_set_fill_color(ctx, th->sky);
      graphics_fill_rect(ctx, GRect(clear_x, clear_y, clear_w, clear_h), 0, GCornerNone);
      ctx_restore_stars_in_rect(ctx, year, stars, th, clear_x, clear_y, clear_w, clear_h);
    }
    s_bt_valid = true;
    s_bt_shown = false;
    s_bt_theme = s_theme_idx;
    return;
  }

  graphics_context_set_fill_color(ctx, th->sky);
  graphics_fill_rect(ctx, GRect(clear_x, clear_y, clear_w, clear_h), 0, GCornerNone);
  draw_bit_rows_u8_1x(ctx, YL_BT_OFF_ICON, BT_ICON_H, BT_ICON_W, BT_X, BT_Y, th->sky_muted);
  s_bt_valid = true;
  s_bt_shown = true;
  s_bt_theme = s_theme_idx;
}

static void draw_ruler_bar(GContext *ctx, int16_t left, int16_t right, int16_t dot_x,
                           const YlSolarPhase *phase, const YlTheme *th, bool show_rain) {
  const int16_t y = RULER_Y;
  graphics_context_set_fill_color(ctx, th->ink);
  graphics_fill_rect(ctx, GRect(left, y, right - left + 1, 1), 0, GCornerNone);
  graphics_fill_rect(ctx, GRect(left, y - 3, 1, 7), 0, GCornerNone);
  graphics_fill_rect(ctx, GRect(right, y - 3, 1, 7), 0, GCornerNone);
  if (show_rain) {
    YlRulerSpan bars[YL_MAX_RAIN_SPANS];
    int n_bars = yl_ruler_rain_spans(&s_wx, phase, left, right, bars, YL_MAX_RAIN_SPANS);
    for (int i = 0; i < n_bars; i++)
      graphics_fill_rect(ctx, GRect(bars[i].x0, y - 1, bars[i].x1 - bars[i].x0 + 1, 3), 0, GCornerNone);
  }
  if (dot_x >= 0) {
    graphics_context_set_fill_color(ctx, th->paper);
    graphics_fill_rect(ctx, GRect(dot_x - 5, y - 5, 11, 11), 0, GCornerNone);
    graphics_context_set_fill_color(ctx, th->ink);
    graphics_fill_rect(ctx, GRect(dot_x - 3, y - 4, 7, 9), 0, GCornerNone);
    graphics_fill_rect(ctx, GRect(dot_x - 4, y - 3, 9, 7), 0, GCornerNone);
  }
}

static void update_solar_labels(const YlSolarPhase *phase, bool is_24h) {
  int night = (phase && phase->valid && phase->night) ? 1 : 0;
  int64_t start = (phase && phase->valid) ? phase->start : 0;
  int64_t end = (phase && phase->valid) ? phase->end : 0;
  bool has_off = (phase && phase->valid) ? phase->has_offset : (s_wx.has_weather != 0);
  int32_t off = (phase && phase->valid) ? phase->utc_offset : (s_wx.has_weather ? s_wx.utc_offset : 0);
  int m24 = is_24h ? 1 : 0;
  if (s_r_night == night && s_r_start == start && s_r_end == end &&
      s_r_has_offset == has_off && s_r_offset == off && s_r_24h == m24)
    return;
  s_r_night = night;
  s_r_start = start;
  s_r_end = end;
  s_r_has_offset = has_off;
  s_r_offset = off;
  s_r_24h = m24;

  char t_start[10], t_end[10];
  int lh = 0, lm = 0;
  if (!has_off && start > 0) {
    time_t ts = (time_t)start;
    struct tm *lt = localtime(&ts);
    if (lt) { lh = lt->tm_hour; lm = lt->tm_min; }
  }
  yl_format_solar_time(start, has_off, off, is_24h, lh, lm, t_start, sizeof(t_start));
  lh = 0; lm = 0;
  if (!has_off && end > 0) {
    time_t te = (time_t)end;
    struct tm *lt = localtime(&te);
    if (lt) { lh = lt->tm_hour; lm = lt->tm_min; }
  }
  yl_format_solar_time(end, has_off, off, is_24h, lh, lm, t_end, sizeof(t_end));
#if COMPACT_SOLAR_LABELS
  snprintf(s_r_start_text, sizeof(s_r_start_text), "%s%s", night ? "S " : "R ", t_start);
  snprintf(s_r_end_text, sizeof(s_r_end_text), "%s%s", night ? "R " : "S ", t_end);
#else
  snprintf(s_r_start_text, sizeof(s_r_start_text), "%s%s", night ? "SET " : "RISE ", t_start);
  snprintf(s_r_end_text, sizeof(s_r_end_text), "%s%s", night ? "RISE " : "SET ", t_end);
#endif
}

static bool point_near_rim(int16_t px, int16_t py) {
  if (px < 0)
    return false;
  int32_t rim_r = GLOBE_R - 6;
  int32_t dx = px - GLOBE_CX;
  int32_t dy = py - GLOBE_CY;
  return (dx * dx + dy * dy) > (rim_r * rim_r);
}

static void layer_update_proc(Layer *layer, GContext *ctx) {
  GRect full_bounds = layer_get_bounds(layer);
  GRect unobs = layer_get_unobstructed_bounds(layer);
  int16_t w = unobs.size.w;
  int16_t h = unobs.size.h;
  int16_t hud_y = h - CLOCK_H;
  if (hud_y > MAP_H) hud_y = MAP_H;
  int16_t hud_h = full_bounds.size.h - hud_y;

  time_t now_t = time(NULL);
  int64_t now_sec = (int64_t)now_t;
  struct tm lt_copy;
  struct tm *lt_ptr = localtime(&now_t);
  if (lt_ptr) lt_copy = *lt_ptr;
  else memset(&lt_copy, 0, sizeof(lt_copy));

  if (s_wx.has_weather && (now_sec - s_wx.updated_at) >= YL_STALE_SEC)
    s_stale = true;

  double orig_lat, orig_lon;
  yl_view_origin(s_wx.has_loc != 0, s_wx.lat, s_wx.lon, &orig_lat, &orig_lon);
  int32_t orig_lon_e4 = deg_to_e4(orig_lon);
  int32_t orig_lat_e4 = deg_to_e4(orig_lat);
  bool has_loc = s_wx.has_loc != 0;
  int32_t pin_lon_e4 = has_loc ? deg_to_e4(s_wx.lon) : 99990000;
  int32_t pin_lat_e4 = has_loc ? deg_to_e4(s_wx.lat) : 99990000;
  int64_t step = now_sec / YL_TERMINATOR_SEC;

  int year = lt_copy.tm_year + 1900;
  int day_key = year * 512 + lt_copy.tm_mon * 32 + lt_copy.tm_mday;
  if (day_key != s_d_day_key) {
    s_d_day_key = day_key;
    snprintf(s_d_date_text, sizeof(s_d_date_text), "%s %s %d",
             DAYS[(unsigned)lt_copy.tm_wday % 7], MONTHS[(unsigned)lt_copy.tm_mon % 12], lt_copy.tm_mday);
    s_d_stars = yl_lit_star_count(lt_copy.tm_yday);
  }
  int stars = s_d_stars;

  bool show_moon = (s_flags & YL_FLAG_HIDE_MOON) == 0;
  bool show_rain = (s_flags & YL_FLAG_HIDE_RAIN) == 0;
  bool can_shade = has_loc || s_default_globe;
  bool globe_dirty = can_shade && (s_force_full || s_g_lon_e4 != orig_lon_e4 ||
                                   s_g_lat_e4 != orig_lat_e4 || s_g_has_loc != has_loc ||
                                   s_g_pin_lon_e4 != pin_lon_e4 || s_g_pin_lat_e4 != pin_lat_e4 ||
                                   s_g_step != step || s_g_stars != stars ||
                                   s_g_theme != s_theme_idx || s_g_show_moon != show_moon);

  int bat_percent = s_battery.charge_percent;
  if (bat_percent > 100) bat_percent = 100;
  bool bat_charging = s_battery.is_charging;
  bool show_bat = should_show_battery(bat_percent, bat_charging);
  bool bat_dirty = s_force_full || !s_bat_valid || s_bat_shown != show_bat ||
                   (show_bat && (s_bat_percent != bat_percent || s_bat_charging != bat_charging)) ||
                   s_bat_theme != s_theme_idx;

  bool show_bt_off = !s_bt_connected && ((s_flags & YL_FLAG_HIDE_BT_ICON) == 0);
  bool bt_dirty = s_force_full || !s_bt_valid || s_bt_shown != show_bt_off ||
                  s_bt_theme != s_theme_idx;

  YlSolarPhase phase = yl_solar_phase_for(&s_wx, now_sec, &s_solar_cache);
  bool is_24h = clock_is_24h_style();
  update_solar_labels(&phase, is_24h);

  int16_t r_left = SOLAR_INSET;
  int16_t r_right = w - SOLAR_INSET - 1;
  int16_t ruler_x = -1;
  if (phase.valid && phase.end > phase.start) {
    double frac = (double)(now_sec - phase.start) / (double)(phase.end - phase.start);
    if (frac < 0.0) frac = 0.0;
    if (frac > 1.0) frac = 1.0;
    ruler_x = (int16_t)(r_left + (int16_t)llround(frac * (double)(r_right - r_left)));
  }

  int mood = (int)yl_icon_mood(&s_wx, now_sec, &phase);
  if (step != s_d_moon_step) {
    s_d_moon_step = step;
    s_d_moon = yl_moon_phase_index(now_sec);
  }
  int moon = s_d_moon;

  const YlTheme *th = &s_themes[s_theme_idx];
  GColor ink = (s_stale || !s_wx.has_weather) ? th->muted : th->ink;
  uint32_t rain_sig = rain_signature(&s_wx);
  bool hud_body_dirty = s_force_full || !s_h_valid ||
    s_h_w != w || s_h_h != h || s_h_day_key != day_key ||
    s_h_ink != ink.argb || s_h_mood != mood || s_h_moon != moon ||
    s_h_stale != s_stale || s_h_has_wx != (s_wx.has_weather != 0) ||
    (s_wx.has_weather && s_h_temp != s_wx.temp) ||
    s_h_rain_hash != rain_sig || s_h_show_rain != show_rain ||
    strcmp(s_h_start_text, s_r_start_text) != 0 ||
    strcmp(s_h_end_text, s_r_end_text) != 0;
  bool dot_moved = (s_h_ruler_x != ruler_x);
  int time_key = (lt_copy.tm_hour * 60 + lt_copy.tm_min) * 2 + (is_24h ? 1 : 0);

  if (can_shade && !globe_dirty && !bat_dirty && !bt_dirty && !hud_body_dirty && !dot_moved &&
      s_h_valid && s_h_time_key == time_key)
    return;

  bool redraw_hud_body = hud_body_dirty || (dot_moved && h < full_bounds.size.h);
  bool full_hud = !can_shade || redraw_hud_body;
  bool ruler_only = !full_hud && dot_moved;

  bool sky_redrawn = false;
  if (!can_shade) {
    graphics_context_set_fill_color(ctx, th->sky);
    graphics_fill_rect(ctx, GRect(0, 0, MAP_W, MAP_H), 0, GCornerNone);
    sky_redrawn = true;
  } else if (globe_dirty) {
    bool marker_near_rim = point_near_rim(s_g_sun_x, s_g_sun_y) ||
                           point_near_rim(s_g_moon_x, s_g_moon_y);
    bool sky_dirty = s_force_full || s_g_lon_e4 != orig_lon_e4 || s_g_lat_e4 != orig_lat_e4 ||
                     s_g_stars != stars || s_g_theme != s_theme_idx || s_g_step < 0 ||
                     marker_near_rim;

    YlSun sun = yl_sun_at(now_sec);
    double moon_lon = 0.0, moon_lat = 0.0;
    if (show_moon)
      yl_moon_at(now_sec, &moon_lon, &moon_lat);
    // Load/compute land mask before capturing the framebuffer so flash I/O and
    // transient malloc never execute while holding the framebuffer lock.
    ensure_land_ready(orig_lon, orig_lat);
    GBitmap *fb = graphics_capture_frame_buffer(ctx);
    if (fb) {
      if (sky_dirty)
        fb_fill_rect(fb, 0, 0, MAP_W, MAP_H, th->sky);
      fb_draw_map(fb, &sun, orig_lat, orig_lon);
      if (sky_dirty)
        fb_draw_year_stars(fb, year, stars, th);
      double lat0 = orig_lat * (YL_PI / 180.0);
      double sin_lat0 = sin(lat0);
      double cos_lat0 = cos(lat0);
      double lon0 = orig_lon * (YL_PI / 180.0);
      YlPoint sun_pip = yl_project_globe(&s_geom, sun.lon, sun.lat, lon0, sin_lat0, cos_lat0);
      if (sun_pip.visible)
        fb_draw_sun_mark(fb, sun_pip.x, sun_pip.y);
      YlPoint moon_pip = { 0, 0, false };
      if (show_moon) {
        moon_pip = yl_project_globe(&s_geom, moon_lon, moon_lat, lon0, sin_lat0, cos_lat0);
        if (moon_pip.visible)
          fb_draw_moon_mark(fb, moon_pip.x, moon_pip.y);
      }
      if (s_wx.has_loc) {
        YlPoint pin = yl_project_globe(&s_geom, s_wx.lon, s_wx.lat, lon0, sin_lat0, cos_lat0);
        if (pin.visible)
          fb_draw_location_pin(fb, pin.x, pin.y);
      }
      graphics_release_frame_buffer(ctx, fb);
      s_g_lon_e4 = orig_lon_e4;
      s_g_lat_e4 = orig_lat_e4;
      s_g_has_loc = has_loc;
      s_g_pin_lon_e4 = pin_lon_e4;
      s_g_pin_lat_e4 = pin_lat_e4;
      s_g_step = step;
      s_g_stars = stars;
      s_g_theme = s_theme_idx;
      s_g_show_moon = show_moon;
      s_g_sun_x = sun_pip.visible ? sun_pip.x : -1;
      s_g_sun_y = sun_pip.visible ? sun_pip.y : -1;
      s_g_moon_x = moon_pip.visible ? moon_pip.x : -1;
      s_g_moon_y = moon_pip.visible ? moon_pip.y : -1;
      sky_redrawn = sky_dirty;
      schedule_land_save();
    }
  }

  if (sky_redrawn || bat_dirty)
    draw_battery(ctx, th, bat_percent, bat_charging, show_bat, can_shade && !sky_redrawn, year, stars);
  if (sky_redrawn || bt_dirty)
    draw_bt_indicator(ctx, th, show_bt_off, can_shade && !sky_redrawn, year, stars);

  // Clear HUD or tight clock band only.
  graphics_context_set_fill_color(ctx, th->paper);
  if (full_hud) {
    graphics_fill_rect(ctx, GRect(0, hud_y, w, hud_h), 0, GCornerNone);
  } else {
    int16_t strip_y = (int16_t)(hud_y + TIME_STRIP_Y_OFF);
    int16_t strip_h = TIME_STRIP_H;
    if (hud_y < MAP_H) {
      strip_y = hud_y;
      strip_h = CLOCK_H;
    }
    graphics_fill_rect(ctx, GRect(0, strip_y, w, strip_h), 0, GCornerNone);
  }

  char time_str[8];
  yl_format_time(lt_copy.tm_hour, lt_copy.tm_min, is_24h, time_str, sizeof(time_str));
  int16_t time_w = text_width(time_str, s_time_font);
  int16_t time_x = (int16_t)((w - time_w) / 2);
  graphics_context_set_text_color(ctx, th->ink);
  graphics_draw_text(ctx, time_str, s_time_font,
                     GRect(time_x, hud_y - TIME_TOP_OFFSET, time_w + 8, CLOCK_H + TIME_TOP_OFFSET),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, NULL);
  if (!is_24h) {
    const char *period = lt_copy.tm_hour < 12 ? "AM" : "PM";
    graphics_context_set_text_color(ctx, th->muted);
    graphics_draw_text(ctx, period, s_small_font, GRect(time_x + time_w + 4, hud_y + PERIOD_Y_OFF, 28, 18),
                       GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, NULL);
  }
  s_h_time_key = time_key;

  if (full_hud) {
    char weather_str[12];
    if (s_wx.has_weather)
      snprintf(weather_str, sizeof(weather_str), "%d\xC2\xB0%s", (int)s_wx.temp, s_stale ? "!" : "");
    else
      snprintf(weather_str, sizeof(weather_str), "--\xC2\xB0");

    draw_tracked(ctx, s_d_date_text, s_date_font, th->ink, CAPTION_INSET, CAPTION_Y - DATE_Y_OFF);
#if MOON_SCALE_2X
    draw_bit_rows_u8_2x(ctx, YL_MOON_DATA, moon * 7, 7,
                        (int16_t)(CAPTION_INSET + tracked_width(s_d_date_text, s_date_font) + 8),
                        CAPTION_Y + MOON_Y_OFF, th->ink);
#else
    draw_bit_rows_u8_1x(ctx, YL_MOON_DATA + moon * 7, 7, 7,
                        (int16_t)(CAPTION_INSET + tracked_width(s_d_date_text, s_date_font) + 5),
                        CAPTION_Y + MOON_Y_OFF, th->ink);
#endif
    int16_t weather_x = (int16_t)(w - CAPTION_INSET - tracked_width(weather_str, s_date_font));
    draw_tracked(ctx, weather_str, s_date_font, ink, weather_x, CAPTION_Y - DATE_Y_OFF);
    if (mood >= 0)
      draw_bit_rows_u16(ctx, YL_WEATHER_ICONS, mood * 16, 16,
                        (int16_t)(weather_x - ICON_GAP), CAPTION_Y + ICON_Y_OFF, ink);

    draw_ruler_bar(ctx, r_left, r_right, ruler_x, &phase, th, show_rain);
    draw_tracked(ctx, s_r_start_text, s_small_font, th->ink, SOLAR_LABEL_INSET, SOLAR_LABEL_Y - 2);
    draw_tracked(ctx, s_r_end_text, s_small_font, th->ink,
                 (int16_t)(w - SOLAR_LABEL_INSET - tracked_width(s_r_end_text, s_small_font)),
                 SOLAR_LABEL_Y - 2);

    s_h_valid = true;
    s_h_w = w;
    s_h_h = h;
    s_h_day_key = day_key;
    s_h_temp = s_wx.temp;
    s_h_has_wx = (s_wx.has_weather != 0);
    s_h_stale = s_stale;
    s_h_ink = ink.argb;
    s_h_mood = mood;
    s_h_moon = moon;
    s_h_ruler_x = ruler_x;
    s_h_rain_hash = rain_sig;
    s_h_show_rain = show_rain;
    strncpy(s_h_start_text, s_r_start_text, sizeof(s_h_start_text) - 1);
    s_h_start_text[sizeof(s_h_start_text) - 1] = '\0';
    strncpy(s_h_end_text, s_r_end_text, sizeof(s_h_end_text) - 1);
    s_h_end_text[sizeof(s_h_end_text) - 1] = '\0';
  } else if (ruler_only) {
    graphics_context_set_fill_color(ctx, th->paper);
    graphics_fill_rect(ctx, GRect(0, RULER_Y - 5, w, 11), 0, GCornerNone);
    draw_ruler_bar(ctx, r_left, r_right, ruler_x, &phase, th, show_rain);
    s_h_ruler_x = ruler_x;
  }

  s_force_full = false;
}

static void weather_failed(void) {
  int64_t now_sec = (int64_t)time(NULL);
  if (s_wx.has_weather && (now_sec - s_wx.updated_at) >= YL_STALE_SEC)
    s_stale = true;
  if (!s_wx.has_loc)
    s_default_globe = true;
  if (s_layer)
    layer_mark_dirty(s_layer);
}

static bool apply_theme(int idx, bool from_persist) {
  if (idx < 0 || idx >= 5 || idx == s_theme_idx)
    return false;
  s_theme_idx = idx;
  invalidate_all();
  if (!from_persist)
    persist_write_int(PERSIST_KEY_THEME, idx);
  return true;
}

static bool apply_flags(uint32_t flags, bool from_persist) {
  flags &= 0x3Fu;
  if (flags == s_flags)
    return false;
  s_flags = flags;
  if (!from_persist)
    persist_write_int(PERSIST_KEY_FLAGS, (int32_t)flags);
  return true;
}

static bool tuple_to_int32(const Tuple *t, int32_t *out) {
  if (!t)
    return false;
  if (t->type == TUPLE_INT) {
    if (t->length == 1) { *out = t->value->int8; return true; }
    if (t->length == 2) { *out = t->value->int16; return true; }
    if (t->length == 4) { *out = t->value->int32; return true; }
  } else if (t->type == TUPLE_UINT) {
    if (t->length == 1) { *out = (int32_t)t->value->uint8; return true; }
    if (t->length == 2) { *out = (int32_t)t->value->uint16; return true; }
    if (t->length == 4) { *out = (int32_t)t->value->uint32; return true; }
  }
  return false;
}

static void inbox_received_cb(DictionaryIterator *iter, void *context) {
  (void)context;
  bool ui_changed = false;
  int32_t val = 0;
  if (tuple_to_int32(dict_find(iter, MESSAGE_KEY_THEME), &val))
    ui_changed = apply_theme((int)val, false) || ui_changed;

  if (tuple_to_int32(dict_find(iter, MESSAGE_KEY_FLAGS), &val))
    ui_changed = apply_flags((uint32_t)val, false) || ui_changed;

  Tuple *t_payload = dict_find(iter, MESSAGE_KEY_PAYLOAD);
  if (t_payload && t_payload->type == TUPLE_CSTRING) {
    int64_t now_sec = (int64_t)time(NULL);
    YlPersistWx parsed;
    YlParseResult res = yl_parse_payload(t_payload->value->cstring, now_sec, &parsed);
    if (res == YL_PARSE_ERROR) {
      weather_failed();
      return;
    }
    clear_startup_timers();
    if (res == YL_PARSE_LOC_ONLY) {
      bool moved = !s_wx.has_loc ||
                   fabs((double)s_wx.lat - (double)parsed.lat) > 0.05 ||
                   fabs((double)s_wx.lon - (double)parsed.lon) > 0.05;
      if (moved) {
        s_wx = parsed;
        s_stale = false;
      } else {
        s_wx.has_loc = 1;
        s_wx.lat = parsed.lat;
        s_wx.lon = parsed.lon;
      }
      s_solar_cache.valid = false;
      weather_failed();
      return;
    }
    bool changed = !wx_content_equal(&s_wx, &parsed);
    bool was_stale = s_stale;
    s_wx = parsed;
    s_stale = (now_sec - s_wx.updated_at) >= YL_STALE_SEC;
    if (changed)
      s_solar_cache.valid = false;
    save_wx_persist();
    if (changed || was_stale != s_stale || ui_changed || !s_h_valid) {
      if (s_layer)
        layer_mark_dirty(s_layer);
    }
  } else if (ui_changed && s_layer) {
    layer_mark_dirty(s_layer);
  }
}

static void outbox_failed_cb(DictionaryIterator *iter, AppMessageResult reason, void *context) {
  (void)iter;
  (void)reason;
  (void)context;
  s_sync_requested = false;
}

static void default_timer_cb(void *data) {
  (void)data;
  s_default_timer = NULL;
  if (!s_wx.has_loc) {
    s_default_globe = true;
    s_sync_requested = false;
    request_sync_if_cold();
    if (s_layer)
      layer_mark_dirty(s_layer);
  }
}

static void sync_timer_cb(void *data) {
  (void)data;
  s_sync_timer = NULL;
  if (!s_wx.has_loc) {
    s_sync_requested = false;
    request_sync_if_cold();
  }
}

static void fail_timer_cb(void *data) {
  (void)data;
  s_fail_timer = NULL;
  if (!s_wx.has_loc)
    weather_failed();
}

static void tick_handler(struct tm *tick_time, TimeUnits units_changed) {
  (void)tick_time;
  if (units_changed & HOUR_UNIT)
    send_cmd(1);
  if (s_layer)
    layer_mark_dirty(s_layer);
}

static void battery_handler(BatteryChargeState charge) {
  bool visual_changed = (charge.charge_percent != s_battery.charge_percent) ||
                        (charge.is_charging != s_battery.is_charging);
  s_battery = charge;
  if (visual_changed && s_layer)
    layer_mark_dirty(s_layer);
}

static void bt_handler(bool connected) {
  bool was_connected = s_bt_connected;
  s_bt_connected = connected;
  if (connected) {
    if (!s_wx.has_loc) {
      request_sync_if_cold();
    } else if (!was_connected) {
      int64_t now_sec = (int64_t)time(NULL);
      if (!s_wx.has_weather || s_stale || (now_sec - s_wx.updated_at) >= YL_STALE_SEC)
        send_cmd(1);
    }
  } else if (was_connected && (s_flags & YL_FLAG_BT_VIBE) && !quiet_time_is_active()) {
    vibes_short_pulse();
  }
  if (was_connected != connected && s_layer)
    layer_mark_dirty(s_layer);
}

static void focus_did_handler(bool in_focus) {
  if (in_focus) {
    invalidate_all();
    if (s_layer)
      layer_mark_dirty(s_layer);
  }
}

static void unobstructed_change_handler(AnimationProgress progress, void *context) {
  (void)progress;
  (void)context;
  invalidate_all();
  if (s_layer)
    layer_mark_dirty(s_layer);
}

static void unobstructed_did_change_handler(void *context) {
  (void)context;
  invalidate_all();
  if (s_layer)
    layer_mark_dirty(s_layer);
}

static void window_load(Window *window) {
  Layer *root = window_get_root_layer(window);
  GRect bounds = layer_get_bounds(root);
  s_time_font = fonts_get_system_font(TIME_FONT_KEY);
  s_date_font = fonts_get_system_font(DATE_FONT_KEY);
  s_small_font = fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD);

  s_layer = layer_create(bounds);
  layer_set_update_proc(s_layer, layer_update_proc);
  layer_add_child(root, s_layer);
}

static void window_unload(Window *window) {
  (void)window;
  layer_destroy(s_layer);
  s_layer = NULL;
}

static void restore_persist(void) {
  if (persist_exists(PERSIST_KEY_THEME))
    apply_theme((int)persist_read_int(PERSIST_KEY_THEME), true);
  if (persist_exists(PERSIST_KEY_FLAGS))
    apply_flags((uint32_t)persist_read_int(PERSIST_KEY_FLAGS), true);

  YlPersistWx stored;
  if (persist_read_data(PERSIST_KEY_WX, &stored, sizeof(stored)) == (int)sizeof(stored) &&
      yl_persist_wx_valid(&stored)) {
    s_wx = stored;
    s_persisted_wx = stored;
    s_has_persisted_wx = true;
    int64_t now_sec = (int64_t)time(NULL);
    s_stale = s_wx.has_weather && (now_sec - s_wx.updated_at) >= YL_STALE_SEC;
  }
}

static void init(void) {
  init_themes();
  yl_globe_geom_init(&s_geom, MAP_W, MAP_H, GLOBE_CX, GLOBE_CY, GLOBE_R);
  restore_persist();
  s_battery = battery_state_service_peek();
  s_bt_connected = connection_service_peek_pebble_app_connection();

  s_window = window_create();
  window_set_background_color(s_window, GColorClear);
  window_set_window_handlers(s_window, (WindowHandlers){
    .load = window_load,
    .unload = window_unload,
  });
  window_stack_push(s_window, false);

  app_message_register_inbox_received(inbox_received_cb);
  app_message_register_outbox_failed(outbox_failed_cb);
  app_message_open(512, 64);

  tick_timer_service_subscribe(MINUTE_UNIT, tick_handler);
  battery_state_service_subscribe(battery_handler);
  connection_service_subscribe((ConnectionHandlers){
    .pebble_app_connection_handler = bt_handler,
  });
  app_focus_service_subscribe_handlers((AppFocusHandlers){
    .did_focus = focus_did_handler,
  });
  unobstructed_area_service_subscribe((UnobstructedAreaHandlers){
    .change = unobstructed_change_handler,
    .did_change = unobstructed_did_change_handler,
  }, NULL);

  if (!s_wx.has_loc) {
    s_default_timer = app_timer_register(2000, default_timer_cb, NULL);
    s_sync_timer = app_timer_register(6000, sync_timer_cb, NULL);
    s_fail_timer = app_timer_register(30000, fail_timer_cb, NULL);
  }
}

static void deinit(void) {
  clear_startup_timers();
  if (s_land_save_timer) {
    app_timer_cancel(s_land_save_timer);
    s_land_save_timer = NULL;
  }
  unobstructed_area_service_unsubscribe();
  app_focus_service_unsubscribe();
  connection_service_unsubscribe();
  battery_state_service_unsubscribe();
  tick_timer_service_unsubscribe();
  window_destroy(s_window);
}

int main(void) {
  init();
  app_event_loop();
  deinit();
}
