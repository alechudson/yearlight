#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

#define YL_PI 3.14159265358979323846
#define YL_TERMINATOR_SEC 1800
#define YL_STALE_SEC 7200
#define YL_GLOBE_TILT_MAX 40.0
#define YL_PERSIST_VERSION 2
#define YL_LAND_CACHE_VERSION 2
#define YL_LAND_CHUNK_BYTES 240
#define YL_MAX_RAIN_SPANS 8

// User display/behavior preference flags (0 = all defaults enabled).
#define YL_FLAG_BAT_MASK     0x03  // 0=always, 1=low/charging only, 2=off
#define YL_FLAG_BAT_ALWAYS   0x00
#define YL_FLAG_BAT_LOW_ONLY 0x01
#define YL_FLAG_BAT_OFF      0x02
#define YL_FLAG_HIDE_MOON    0x04
#define YL_FLAG_HIDE_RAIN    0x08
#define YL_FLAG_BT_VIBE      0x10
#define YL_FLAG_HIDE_BT_ICON 0x20

typedef enum {
  YL_ICON_NONE = -1,
  YL_ICON_CLEAR = 0,
  YL_ICON_MOON = 1,
  YL_ICON_CLOUD = 2,
  YL_ICON_FOG = 3,
  YL_ICON_RAIN = 4,
  YL_ICON_SNOW = 5,
  YL_ICON_STORM = 6,
} YlIconMood;

typedef enum {
  YL_PARSE_ERROR = 0,
  YL_PARSE_LOC_ONLY = 1,
  YL_PARSE_FULL = 2,
} YlParseResult;

typedef struct {
  double sin_x;
  double cos_x;
  double sin_y;
  double cos_y;
  double lon;
  double lat;
} YlSun;

typedef struct {
  int16_t x;
  int16_t y;
  bool visible;
} YlPoint;

typedef struct __attribute__((packed)) {
  int32_t day;
  int64_t sunrise; // Unix seconds, 0 if missing
  int64_t sunset;  // Unix seconds, 0 if missing
} YlSolarDay;

typedef struct {
  bool valid;
  bool night;
  int64_t start;
  int64_t end;
  bool has_offset;
  int32_t utc_offset;
} YlSolarPhase;

typedef struct __attribute__((packed)) {
  int64_t start; // Unix seconds
  int64_t end;   // Unix seconds
} YlRainSpan;

typedef struct {
  int16_t x0;
  int16_t x1;
} YlRulerSpan;

typedef struct __attribute__((packed)) {
  uint8_t version;
  uint8_t has_loc;
  uint8_t has_weather;
  uint8_t has_stamp;
  float lat;
  float lon;
  int64_t updated_at; // Unix seconds
  int16_t temp;
  int16_t code;
  int32_t utc_offset;
  uint8_t solar_count;
  YlSolarDay solar_days[4];
  uint8_t rain_count;
  YlRainSpan rain_spans[YL_MAX_RAIN_SPANS];
} YlPersistWx;

typedef struct {
  int16_t map_w;
  int16_t map_h;
  int16_t cx;
  int16_t cy;
  int16_t r;
  int16_t x0;
  int16_t x1;
  int16_t y0;
  int16_t y1;
  int16_t sample_w;
  int16_t sample_h;
  uint16_t land_bytes;
  uint16_t disc_samples;
  uint16_t disc_bytes;
} YlGlobeGeom;

typedef struct __attribute__((packed)) {
  uint16_t version;
  uint16_t bytes;
  int16_t cx;
  int16_t cy;
  int16_t r;
  int16_t x0;
  int16_t y0;
  int16_t sample_w;
  int16_t sample_h;
  uint32_t mask_hash;
  uint32_t checksum;
  double lon;
  double lat;
} YlLandHead;

typedef bool (*YlLandReadFn)(uint32_t key, void *buf, size_t len, void *ctx);
typedef bool (*YlLandWriteFn)(uint32_t key, const void *buf, size_t len, void *ctx);

typedef struct {
  double vx;
  double vy;
  double vz;
  double vz2;
  double A;
} YlSunFrame;

typedef struct {
  int16_t x_min;
  int16_t x_max;
  int16_t c0;
  int16_t c1;
  uint8_t n0;
  bool valid;
} YlScanline;

typedef struct {
  int32_t k;
  float lat;
  float lon;
  bool valid;
  YlSolarDay days[3];
} YlComputedSolarCache;

void yl_globe_geom_init(YlGlobeGeom *g, int16_t map_w, int16_t map_h, int16_t cx, int16_t cy, int16_t r);
bool yl_globe_row_span(const YlGlobeGeom *g, int16_t y, int16_t *out_x_min, int16_t *out_x_max);
void yl_view_origin(bool has_loc, double lat, double lon, double *out_lat, double *out_lon);

YlSun yl_sun_at(int64_t unix_sec);
void yl_moon_at(int64_t unix_sec, double *out_lon, double *out_lat);
bool yl_is_night_lon_lat(double lon, double lat, const YlSun *sun);
YlPoint yl_project_globe(const YlGlobeGeom *g, double lon, double lat, double lon0, double sin_lat0, double cos_lat0);

void yl_cache_land(const YlGlobeGeom *g, const uint8_t *world_mask,
                   double lon_deg, double lat_deg, uint8_t *land_bits);
void yl_sun_frame_init(const YlSun *sun, double lon0, double sin_lat0, double cos_lat0, YlSunFrame *out);
YlScanline yl_scanline_terminator(const YlGlobeGeom *g, const YlSunFrame *sf, int16_t y);

uint32_t yl_fnv1a(uint32_t h, const uint8_t *data, size_t n);
uint32_t yl_world_mask_hash(const uint8_t *world_mask, size_t len);
void yl_land_head_init(YlLandHead *head, const YlGlobeGeom *g, double lon, double lat,
                       uint32_t mask_hash, uint32_t checksum);
bool yl_land_save_chunks(const YlGlobeGeom *g, const uint8_t *land_bits, double lon, double lat,
                         uint32_t mask_hash, uint32_t head_key, uint32_t data_key_base,
                         YlLandWriteFn write_fn, void *ctx);
bool yl_land_load_chunks(const YlGlobeGeom *g, double lon, double lat, uint32_t mask_hash,
                         uint32_t head_key, uint32_t data_key_base,
                         YlLandReadFn read_fn, void *ctx, uint8_t *land_bits);

int yl_battery_fill_width(int percent, int inner_w);

YlSolarDay yl_computed_solar_day(int32_t k, double lat, double lon);
YlSolarPhase yl_solar_phase_in(const YlSolarDay *days, uint8_t count, int64_t now_sec);
YlSolarPhase yl_solar_phase_for(const YlPersistWx *wx, int64_t now_sec, YlComputedSolarCache *cache);

bool yl_valid_wmo_code(int code);
YlIconMood yl_icon_mood(const YlPersistWx *wx, int64_t now_sec, const YlSolarPhase *phase);
int yl_moon_phase_index(int64_t unix_sec);
bool yl_is_leap_year(int year);
int yl_lit_star_count(int yday_0_based);
bool yl_is_season_star(int index, int year);

YlParseResult yl_parse_payload(const char *csv, int64_t now_sec, YlPersistWx *out);
bool yl_persist_wx_valid(const YlPersistWx *wx);
int yl_ruler_rain_spans(const YlPersistWx *wx, const YlSolarPhase *phase,
                        int16_t left, int16_t right, YlRulerSpan *out, int max_out);

void yl_format_time(int hour, int minute, bool is_24h, char *buf, size_t buf_size);
void yl_format_solar_time(int64_t unix_sec, bool has_offset, int32_t utc_offset,
                          bool is_24h, int local_hour, int local_min, char *buf, size_t buf_size);
void yl_unix_to_hms(int64_t unix_sec, int *out_hour, int *out_min);
