#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define YL_HOST_TEST 1
#include "../src/c/assets.h"
#include "../src/c/yearlight_core.h"

#define CHECK(cond, msg) do { \
  if (!(cond)) { \
    fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, msg); \
    exit(1); \
  } \
} while (0)

static int64_t utc_sec(int y, int m, int d, int hh, int mm, int ss) {
  // Howard Hinnant civil-from-days inverse (UTC seconds).
  int yr = y - (m <= 2);
  int era = (yr >= 0 ? yr : yr - 399) / 400;
  int yoe = yr - era * 400;
  int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  int64_t days = (int64_t)era * 146097 + doe - 719468;
  return days * 86400 + hh * 3600 + mm * 60 + ss;
}

static void test_solar_math(void) {
  // Equinox: Greenwich noon is day, midnight is night.
  YlSun s_noon = yl_sun_at(utc_sec(2026, 3, 20, 12, 0, 0));
  YlSun s_mid = yl_sun_at(utc_sec(2026, 3, 20, 0, 0, 0));
  CHECK(!yl_is_night_lon_lat(0, 0, &s_noon), "equinox Greenwich noon is day");
  CHECK(yl_is_night_lon_lat(0, 0, &s_mid), "equinox Greenwich midnight is night");
  CHECK(fabs(s_noon.lon) < 8.0 && fabs(s_noon.lat) < 3.0, "equinox subsolar near Greenwich");

  // June solstice: Arctic day, Antarctic night.
  for (int h = 0; h < 24; h += 6) {
    YlSun sj = yl_sun_at(utc_sec(2026, 6, 21, h, 0, 0));
    CHECK(!yl_is_night_lon_lat(0, 80, &sj), "June Arctic is day");
    CHECK(yl_is_night_lon_lat(0, -80, &sj), "June Antarctic is night");
  }

  // December solstice: Arctic night, Antarctic day.
  YlSun sd = yl_sun_at(utc_sec(2026, 12, 21, 12, 0, 0));
  CHECK(yl_is_night_lon_lat(0, 80, &sd), "December Arctic is night");
  CHECK(!yl_is_night_lon_lat(0, -80, &sd), "December Antarctic is day");

  // Apparent sunset refraction keeps Greenwich lit past geometric dusk.
  YlSun s1800 = yl_sun_at(utc_sec(2026, 3, 20, 18, 0, 0));
  YlSun s1812 = yl_sun_at(utc_sec(2026, 3, 20, 18, 12, 0));
  CHECK(!yl_is_night_lon_lat(0, 0, &s1800), "apparent sunset 18:00 still day");
  CHECK(yl_is_night_lon_lat(0, 0, &s1812), "apparent sunset 18:12 is night");

  // View origin clamping.
  double olat, olon;
  yl_view_origin(false, 0, 0, &olat, &olon);
  CHECK(olat == 15.0 && olon == -90.0, "default view origin");
  yl_view_origin(true, 80.0, 10.0, &olat, &olon);
  CHECK(olat == 40.0 && olon == 10.0, "north tilt clamped");
  yl_view_origin(true, -75.0, 20.0, &olat, &olon);
  CHECK(olat == -40.0 && olon == 20.0, "south tilt clamped");
}

static void test_scanline_terminator_exact(void) {
  YlGlobeGeom geoms[2];
  yl_globe_geom_init(&geoms[0], 200, 132, 100, 66, 64);
  yl_globe_geom_init(&geoms[1], 260, 150, 130, 78, 70);
  CHECK(geoms[0].land_bytes == 2048, "Emery 1px land_bytes is 2048");
  CHECK(geoms[1].land_bytes == 2450, "Gabbro 1px land_bytes is 2450");
  CHECK(geoms[0].disc_bytes > 1500 && geoms[0].disc_bytes < 1700, "Emery disc_bytes ~1.6 KB");
  CHECK(geoms[1].disc_bytes > 1800 && geoms[1].disc_bytes < 2000, "Gabbro disc_bytes ~1.9 KB");

  int64_t times[4] = {
    utc_sec(2026, 3, 20, 18, 0, 0),
    utc_sec(2026, 6, 21, 12, 0, 0),
    utc_sec(2026, 12, 21, 3, 0, 0),
    utc_sec(2026, 9, 9, 23, 30, 0),
  };

  for (int gi = 0; gi < 2; gi++) {
    const YlGlobeGeom *g = &geoms[gi];
    double lon0 = -97.0 * (YL_PI / 180.0);
    double lat0 = 30.0 * (YL_PI / 180.0);
    double sin_lat0 = sin(lat0), cos_lat0 = cos(lat0);

    for (int ti = 0; ti < 4; ti++) {
      YlSun sun = yl_sun_at(times[ti]);
      YlSunFrame sf;
      yl_sun_frame_init(&sun, lon0, sin_lat0, cos_lat0, &sf);
      for (int16_t y = g->y0; y < g->y1; y++) {
        YlScanline sl = yl_scanline_terminator(g, &sf, y);
        if (!sl.valid) continue;
        CHECK(sl.x_min >= g->x0 && sl.x_max <= g->x1 && sl.x_min < sl.x_max, "scanline bounds");
        double yn = (double)(2 * (g->cy - y) - 1) / (2.0 * (double)g->r);
        for (int16_t x = sl.x_min; x < sl.x_max; x++) {
          double xn = (double)(2 * (x - g->cx) + 1) / (2.0 * (double)g->r);
          double rr = xn * xn + yn * yn;
          CHECK(rr <= 1.0 + 1e-9, "sample on disc");
          double z = sqrt(rr >= 1.0 ? 0.0 : 1.0 - rr);
          double s = yn * cos_lat0 + z * sin_lat0;
          if (s > 1.0) s = 1.0; else if (s < -1.0) s = -1.0;
          double lat = asin(s) * 180.0 / YL_PI;
          double lon = (lon0 + atan2(xn, z * cos_lat0 - yn * sin_lat0)) * 180.0 / YL_PI;
          bool expected = yl_is_night_lon_lat(lon, lat, &sun);
          uint8_t got = (x < sl.c0) ? sl.n0 : (x < sl.c1 ? (uint8_t)(1 - sl.n0) : sl.n0);
          CHECK((got != 0) == expected, "1px quadratic scanline matches exact is_night_lon_lat");
        }
      }
    }
  }
}

static void test_land_cache_accuracy(void) {
  YlGlobeGeom geoms[2];
  yl_globe_geom_init(&geoms[0], 200, 132, 100, 66, 64);
  yl_globe_geom_init(&geoms[1], 260, 150, 130, 78, 70);
  uint8_t bits[2450];

  // Center on Austin, TX (30, -97): center sample must be land.
  yl_cache_land(&geoms[0], YL_WORLD_MASK, -97.0, 30.0, bits);
  int32_t cx_i = (geoms[0].cy - geoms[0].y0) * geoms[0].sample_w + (geoms[0].cx - geoms[0].x0);
  CHECK(((bits[cx_i >> 3] >> (cx_i & 7)) & 1) == 1, "Austin center is land");

  // Center on mid-Pacific (0, -140): center sample must be ocean.
  yl_cache_land(&geoms[0], YL_WORLD_MASK, -140.0, 0.0, bits);
  CHECK(((bits[cx_i >> 3] >> (cx_i & 7)) & 1) == 0, "mid-Pacific center is ocean");

  // Hold integer fixed-point 1px land projection against a floating-point reference across cities.
  const double cities[][2] = {
    { 30.267, -97.743 },  // Austin
    { 51.507,  -0.128 },  // London
    { 35.676, 139.650 },  // Tokyo
    { -33.869, 151.209 }, // Sydney
    { 31.768,  35.214 },  // Jerusalem
    { -12.046, -77.043 }, // Lima
  };
  for (int gi = 0; gi < 2; gi++) {
    const YlGlobeGeom *g = &geoms[gi];
    for (size_t ci = 0; ci < sizeof(cities) / sizeof(cities[0]); ci++) {
      double olat, olon;
      yl_view_origin(true, cities[ci][0], cities[ci][1], &olat, &olon);
      yl_cache_land(g, YL_WORLD_MASK, olon, olat, bits);

      double lon0 = olon * (YL_PI / 180.0);
      double lat0 = olat * (YL_PI / 180.0);
      double sin_lat0 = sin(lat0), cos_lat0 = cos(lat0);
      int diff = 0;
      for (int16_t y = g->y0; y < g->y1; y++) {
        int16_t xs, xe;
        if (!yl_globe_row_span(g, y, &xs, &xe)) continue;
        double yn = (double)(2 * (g->cy - y) - 1) / (2.0 * (double)g->r);
        int32_t row = (int32_t)(y - g->y0) * g->sample_w;
        for (int16_t x = xs; x < xe; x++) {
          double xn = (double)(2 * (x - g->cx) + 1) / (2.0 * (double)g->r);
          double rr = xn * xn + yn * yn;
          double z = sqrt(rr >= 1.0 ? 0.0 : 1.0 - rr);
          double s = yn * cos_lat0 + z * sin_lat0;
          if (s > 1.0) s = 1.0; else if (s < -1.0) s = -1.0;
          int my = (int)((YL_PI * 0.5 - asin(s)) * ((double)YL_MASK_H / YL_PI));
          if (my < 0) my = 0; else if (my >= YL_MASK_H) my = YL_MASK_H - 1;
          int mx = ((int)floor((lon0 + YL_PI + atan2(xn, z * cos_lat0 - yn * sin_lat0)) *
                               ((double)YL_MASK_W / (2.0 * YL_PI)))) % YL_MASK_W;
          if (mx < 0) mx += YL_MASK_W;
          int mi = my * YL_MASK_W + mx;
          int ref_land = (YL_WORLD_MASK[mi >> 3] >> (mi & 7)) & 1;
          int32_t idx = row + (x - g->x0);
          int got_land = (bits[idx >> 3] >> (idx & 7)) & 1;
          if (ref_land != got_land) diff++;
        }
      }
      double pct = 100.0 * (double)diff / (double)g->disc_samples;
      CHECK(pct <= 0.15, "fixed-point 1px globe within 0.15% of float reference");
    }
  }
}

// In-memory Pebble Persist mock for testing checksummed chunked land cache.
#define MOCK_SLOTS 32
typedef struct {
  bool used;
  uint32_t key;
  size_t len;
  uint8_t data[256];
} MockSlot;

typedef struct {
  MockSlot slots[MOCK_SLOTS];
  size_t total_bytes;
} MockPersist;

static bool mock_write(uint32_t key, const void *buf, size_t len, void *ctx) {
  MockPersist *mp = (MockPersist *)ctx;
  if (len > 256) return false;
  for (int i = 0; i < MOCK_SLOTS; i++) {
    if (mp->slots[i].used && mp->slots[i].key == key) {
      mp->total_bytes -= mp->slots[i].len;
      mp->slots[i].len = len;
      memcpy(mp->slots[i].data, buf, len);
      mp->total_bytes += len;
      return true;
    }
  }
  for (int i = 0; i < MOCK_SLOTS; i++) {
    if (!mp->slots[i].used) {
      mp->slots[i].used = true;
      mp->slots[i].key = key;
      mp->slots[i].len = len;
      memcpy(mp->slots[i].data, buf, len);
      mp->total_bytes += len;
      return true;
    }
  }
  return false;
}

static bool mock_read(uint32_t key, void *buf, size_t len, void *ctx) {
  MockPersist *mp = (MockPersist *)ctx;
  for (int i = 0; i < MOCK_SLOTS; i++) {
    if (mp->slots[i].used && mp->slots[i].key == key) {
      if (mp->slots[i].len != len) return false;
      memcpy(buf, mp->slots[i].data, len);
      return true;
    }
  }
  return false;
}

static MockSlot *mock_find(MockPersist *mp, uint32_t key) {
  for (int i = 0; i < MOCK_SLOTS; i++) {
    if (mp->slots[i].used && mp->slots[i].key == key)
      return &mp->slots[i];
  }
  return NULL;
}

static void test_land_persist_chunks(void) {
  YlGlobeGeom geoms[2];
  yl_globe_geom_init(&geoms[0], 200, 132, 100, 66, 64);
  yl_globe_geom_init(&geoms[1], 260, 150, 130, 78, 70);
  uint32_t mhash = yl_world_mask_hash(YL_WORLD_MASK, sizeof(YL_WORLD_MASK));
  CHECK(mhash != 0, "mask hash non-zero");
  CHECK(mhash == YL_WORLD_MASK_HASH, "compile-time YL_WORLD_MASK_HASH matches runtime hash");
  CHECK(sizeof(YlLandHead) <= 256, "YlLandHead fits in 1 Persist key");

  for (int gi = 0; gi < 2; gi++) {
    const YlGlobeGeom *g = &geoms[gi];
    uint8_t computed[2450];
    uint8_t restored[2450];
    yl_cache_land(g, YL_WORLD_MASK, -97.743, 30.267, computed);

    MockPersist mp;
    memset(&mp, 0, sizeof(mp));
    CHECK(yl_land_save_chunks(g, computed, -97.743, 30.267, mhash, 3, 10, mock_write, &mp),
          "save land chunks succeeds");
    // Must fit comfortably under Pebble's 4096-byte total persist budget (with wx + theme).
    CHECK(mp.total_bytes + sizeof(YlPersistWx) + 4 < 2500, "persist usage well under 4KB budget");

    memset(restored, 0xAA, sizeof(restored));
    CHECK(yl_land_load_chunks(g, -97.743, 30.267, mhash, 3, 10, mock_read, &mp, restored),
          "load land chunks succeeds");
    CHECK(memcmp(computed, restored, g->land_bytes) == 0,
          "restored land bits match computed bit-for-bit");

    // Different place must reject.
    CHECK(!yl_land_load_chunks(g, -97.744, 30.267, mhash, 3, 10, mock_read, &mp, restored),
          "different lon rejected");
    CHECK(!yl_land_load_chunks(g, -97.743, 30.268, mhash, 3, 10, mock_read, &mp, restored),
          "different lat rejected");

    // Different mask hash must reject.
    CHECK(!yl_land_load_chunks(g, -97.743, 30.267, mhash ^ 2u, 3, 10, mock_read, &mp, restored),
          "different mask hash rejected");

    // Different geometry must reject.
    YlGlobeGeom shifted = *g;
    shifted.cx += 1;
    CHECK(!yl_land_load_chunks(&shifted, -97.743, 30.267, mhash, 3, 10, mock_read, &mp, restored),
          "shifted geometry rejected");

    // Flipped bit in a data chunk must fail checksum.
    MockSlot *chunk2 = mock_find(&mp, 12);
    CHECK(chunk2 != NULL, "chunk key 12 exists");
    chunk2->data[5] ^= 0x04;
    CHECK(!yl_land_load_chunks(g, -97.743, 30.267, mhash, 3, 10, mock_read, &mp, restored),
          "flipped bit fails checksum");
    chunk2->data[5] ^= 0x04;
    CHECK(yl_land_load_chunks(g, -97.743, 30.267, mhash, 3, 10, mock_read, &mp, restored),
          "restored bit passes checksum again");

    // Missing chunk must fail.
    chunk2->used = false;
    CHECK(!yl_land_load_chunks(g, -97.743, 30.267, mhash, 3, 10, mock_read, &mp, restored),
          "missing data key rejected");
    chunk2->used = true;

    // Short header must fail.
    MockSlot *head = mock_find(&mp, 3);
    CHECK(head != NULL, "header key 3 exists");
    head->len -= 4;
    CHECK(!yl_land_load_chunks(g, -97.743, 30.267, mhash, 3, 10, mock_read, &mp, restored),
          "short header rejected");
  }
}

static void test_moon_sublunar_ephemeris(void) {
  int count = 0;
  long long t_sec;
  double exp_lon, exp_lat;
  double max_err_deg = 0.0;
  while (scanf("%lld %lf %lf", &t_sec, &exp_lon, &exp_lat) == 3) {
    double got_lon = 0.0, got_lat = 0.0;
    yl_moon_at((int64_t)t_sec, &got_lon, &got_lat);
    double dlon = (got_lon - exp_lon) * (YL_PI / 180.0);
    double lat1 = got_lat * (YL_PI / 180.0);
    double lat2 = exp_lat * (YL_PI / 180.0);
    double cos_sep = sin(lat1) * sin(lat2) + cos(lat1) * cos(lat2) * cos(dlon);
    if (cos_sep > 1.0) cos_sep = 1.0;
    if (cos_sep < -1.0) cos_sep = -1.0;
    double err_deg = acos(cos_sep) * (180.0 / YL_PI);
    if (err_deg > max_err_deg) max_err_deg = err_deg;
    CHECK(err_deg <= 0.40, "sub-lunar point within 0.40 deg of astropy ephemeris");
    // Also verify projected marker on Emery and Gabbro stays within 1 pixel of astropy.
    double olat = 31.7683 * (YL_PI / 180.0), olon = 35.2137 * (YL_PI / 180.0);
    YlGlobeGeom g_gabbro;
    yl_globe_geom_init(&g_gabbro, 260, 150, 130, 78, 70);
    YlPoint p_got = yl_project_globe(&g_gabbro, got_lon, got_lat, olon, sin(olat), cos(olat));
    YlPoint p_exp = yl_project_globe(&g_gabbro, exp_lon, exp_lat, olon, sin(olat), cos(olat));
    if (p_got.visible && p_exp.visible) {
      CHECK(abs(p_got.x - p_exp.x) <= 1 && abs(p_got.y - p_exp.y) <= 1,
            "projected sub-lunar marker within 1px of astropy");
    }
    count++;
  }
  CHECK(count == 60, "checked all 60 astropy moon fixture points");
}

static void test_battery(void) {
  CHECK(yl_battery_fill_width(0, 9) == 0, "0% fill is 0");
  CHECK(yl_battery_fill_width(1, 9) == 1, "1% fill is at least 1px");
  CHECK(yl_battery_fill_width(5, 9) == 1, "5% fill is 1px");
  CHECK(yl_battery_fill_width(50, 9) == 5, "50% fill is 5px");
  CHECK(yl_battery_fill_width(100, 9) == 9, "100% fill is full 9px");
  CHECK(yl_battery_fill_width(-10, 9) == 0, "negative clamped to 0");
  CHECK(yl_battery_fill_width(120, 9) == 9, ">100 clamped to full");

  // Layout clearance check for widest case ("100%", ~46px wide):
  // Emery: right=191, top=6, h=9 -> box [144..192, 4..16], globe center (100,66) r=64.
  double edx = 144.0 - 100.0, edy = 16.0 - 66.0;
  CHECK(edx * edx + edy * edy > 64.0 * 64.0, "Emery battery box clear of globe");
  // Gabbro: right=249, top=102, h=9 -> box [202..250, 100..112], globe (130,78) r=70, screen (130,130) r=130.
  double gdx = 202.0 - 130.0, gdy = 100.0 - 78.0;
  CHECK(gdx * gdx + gdy * gdy > 70.0 * 70.0, "Gabbro battery box clear of globe");
  double sdx = 250.0 - 130.0, sdy = 100.0 - 130.0;
  CHECK(sdx * sdx + sdy * sdy <= 130.0 * 130.0, "Gabbro battery box inside round screen");
}

static void test_stars(void) {
  for (int i = 0; i < YL_STAR_N; i++) {
    CHECK(YL_STAR_SHAPE[i] <= 3, "valid star shape");
    // Emery bounds
    int ex = YL_STAR_EMERY_X[i], ey = YL_STAR_EMERY_Y[i];
    CHECK(ex >= 2 && ex <= 197 && ey >= 2 && ey <= 129, "Emery star inside sky");
    double edx = ex + 0.5 - 100.0, edy = ey + 0.5 - 66.0;
    CHECK(edx * edx + edy * edy > 66.0 * 66.0, "Emery star off globe");

    // Gabbro bounds
    int gx = YL_STAR_GABBRO_X[i], gy = YL_STAR_GABBRO_Y[i];
    CHECK(gy + 1 < 150, "Gabbro star above HUD");
    double gdx = gx + 0.5 - 130.0, gdy = gy + 0.5 - 78.0;
    CHECK(gdx * gdx + gdy * gdy > 72.0 * 72.0, "Gabbro star off globe");
    for (int k = 0; k < 4; k++) {
      double px = gx + (k & 1 ? 1 : -1) + 0.5 - 130.0;
      double py = gy + (k & 2 ? 1 : -1) + 0.5 - 130.0;
      CHECK(px * px + py * py <= 130.0 * 130.0, "Gabbro star inside circle");
    }
    for (int j = i + 1; j < YL_STAR_N; j++) {
      int dx = gx - YL_STAR_GABBRO_X[j];
      int dy = gy - YL_STAR_GABBRO_Y[j];
      CHECK(dx * dx + dy * dy >= 16, "Gabbro stars >= 4px apart");
    }

    // 144x168 rect (basalt/diorite/flint) bounds
    int rx = YL_STAR_RECT144_X[i], ry = YL_STAR_RECT144_Y[i];
    CHECK(rx >= 2 && rx <= 141 && ry >= 2 && ry <= 91, "144x168 star inside sky");
    double rdx = rx + 0.5 - 72.0, rdy = ry + 0.5 - 47.0;
    CHECK(rdx * rdx + rdy * rdy > 47.0 * 47.0, "144x168 star off globe");

    // Chalk (180x180 round) bounds
    int cx = YL_STAR_CHALK_X[i], cy = YL_STAR_CHALK_Y[i];
    CHECK(cy + 1 < 96, "Chalk star above HUD");
    double cdx = cx + 0.5 - 90.0, cdy = cy + 0.5 - 50.0;
    CHECK(cdx * cdx + cdy * cdy > 46.0 * 46.0, "Chalk star off globe");
    for (int k = 0; k < 4; k++) {
      double px = cx + (k & 1 ? 1 : -1) + 0.5 - 90.0;
      double py = cy + (k & 2 ? 1 : -1) + 0.5 - 90.0;
      CHECK(px * px + py * py <= 90.0 * 90.0, "Chalk star inside circle");
    }
  }

  CHECK(yl_lit_star_count(0) == 1, "Jan 1 -> 1 star");
  CHECK(yl_lit_star_count(364) == 365, "Dec 31 -> 365 stars");
  CHECK(yl_lit_star_count(365) == 365, "Leap Dec 31 clamped to 365");

  int season_2026 = 0, season_2028 = 0;
  for (int i = 0; i < 365; i++) {
    if (yl_is_season_star(i, 2026)) season_2026++;
    if (yl_is_season_star(i, 2028)) season_2028++;
  }
  CHECK(season_2026 == 4 && season_2028 == 4, "4 season stars per year");
  CHECK(yl_is_season_star(78, 2026) && yl_is_season_star(79, 2028), "leap year shifts season stars");
}

static void test_payload_and_solar_phases(void) {
  CHECK(sizeof(YlPersistWx) <= 256, "YlPersistWx fits in 1 Pebble Persist key");

  YlPersistWx wx;
  int64_t now = utc_sec(2026, 9, 9, 18, 0, 0);
  int64_t sec = utc_sec(2026, 9, 9, 0, 0, 0);

  CHECK(yl_parse_payload("E", now, &wx) == YL_PARSE_ERROR, "E is error");
  CHECK(yl_parse_payload("", now, &wx) == YL_PARSE_ERROR, "empty is error");
  CHECK(yl_parse_payload("91,0,1000,70,0,0", now, &wx) == YL_PARSE_ERROR, "lat > 90 rejected");
  CHECK(yl_parse_payload("30.2,-97.7", now, &wx) == YL_PARSE_LOC_ONLY, "location-only fallback");
  CHECK(fabs(wx.lat - 30.2f) < 0.001f && fabs(wx.lon + 97.7f) < 0.001f, "location-only coords");

  char csv[256];
  snprintf(csv, sizeof(csv), "30,-97,%lld,82.6,0,-18000,%lld,%lld,%lld,%lld,%lld,%lld",
           (long long)(now * 1000LL),
           (long long)(sec + 18000), (long long)(sec + 43200), (long long)(sec + 86400),
           (long long)(sec + 104400), (long long)(sec + 129600), (long long)(sec + 172800));
  CHECK(yl_parse_payload(csv, now, &wx) == YL_PARSE_FULL, "full payload parses");
  CHECK(wx.temp == 83 && wx.code == 0 && wx.utc_offset == -18000, "rounded temp & code");
  CHECK(wx.updated_at == now && wx.has_stamp == 1, "ms updatedAt converted to sec");
  CHECK(wx.solar_count == 2, "2 solar days parsed");

  // Daylight phase, night continuity across midnight, next sunrise.
  YlComputedSolarCache cache = {0};
  YlSolarPhase p_day = yl_solar_phase_for(&wx, now, &cache);
  CHECK(p_day.valid && !p_day.night && p_day.start == sec + 43200 && p_day.end == sec + 86400, "day phase");
  CHECK(yl_icon_mood(&wx, now, &p_day) == YL_ICON_CLEAR, "clear day icon");

  YlSolarPhase p_night1 = yl_solar_phase_for(&wx, utc_sec(2026, 9, 10, 4, 59, 0), &cache);
  YlSolarPhase p_night2 = yl_solar_phase_for(&wx, utc_sec(2026, 9, 10, 5, 1, 0), &cache);
  CHECK(p_night1.valid && p_night1.night && p_night2.valid && p_night2.night, "night crosses local midnight");
  CHECK(p_night1.start == p_night2.start && p_night1.end == p_night2.end, "same night interval");
  CHECK(yl_icon_mood(&wx, utc_sec(2026, 9, 10, 5, 1, 0), &p_night2) == YL_ICON_MOON, "clear night moon icon");

  // Computed solar day matches Open-Meteo within 2 min (Austin 2026-09-25: rise 12:21Z, set 00:23Z+1).
  YlPersistWx loc_only = {0};
  loc_only.has_loc = 1;
  loc_only.lat = 30.3245f;
  loc_only.lon = -97.7286f;
  YlComputedSolarCache cache2 = {0};
  YlSolarPhase comp = yl_solar_phase_for(&loc_only, utc_sec(2026, 9, 25, 18, 0, 0), &cache2);
  CHECK(comp.valid && !comp.night, "computed daytime");
  CHECK(llabs(comp.start - utc_sec(2026, 9, 25, 12, 21, 0)) <= 120, "computed sunrise within 2m");
  CHECK(llabs(comp.end - utc_sec(2026, 9, 26, 0, 23, 0)) <= 120, "computed sunset within 2m");

  // Polar day/night returns no sunrise/sunset.
  YlPersistWx polar = {0};
  polar.has_loc = 1; polar.lat = 80.0f; polar.lon = 15.0f;
  YlComputedSolarCache cache3 = {0};
  CHECK(!yl_solar_phase_for(&polar, utc_sec(2026, 6, 21, 12, 0, 0), &cache3).valid, "polar day");
  CHECK(!yl_solar_phase_for(&polar, utc_sec(2026, 12, 21, 12, 0, 0), &cache3).valid, "polar night");
}

static void test_rain_on_solar_ruler(void) {
  int64_t rise = utc_sec(2026, 10, 31, 12, 44, 0);   // 7:44a local (-5h)
  int64_t set  = utc_sec(2026, 10, 31, 23, 44, 0);   // 6:44p local (-5h)
  int64_t next_rise = utc_sec(2026, 11, 1, 12, 45, 0);
  int64_t now = utc_sec(2026, 10, 31, 19, 10, 0);    // 2:10p local

  // Dry payload (no ';' trailer): rain_count == 0 and 0 ruler bars.
  char csv[384];
  snprintf(csv, sizeof(csv),
           "30,-97,%lld,66,0,-18000,%lld,%lld,%lld,%lld,%lld,%lld",
           (long long)(now * 1000LL),
           (long long)utc_sec(2026, 10, 31, 5, 0, 0), (long long)rise, (long long)set,
           (long long)utc_sec(2026, 11, 1, 5, 0, 0), (long long)next_rise, (long long)(set + 86400));
  YlPersistWx wx;
  CHECK(yl_parse_payload(csv, now, &wx) == YL_PARSE_FULL, "dry payload parses");
  CHECK(wx.rain_count == 0, "dry payload has 0 rain spans");
  YlComputedSolarCache cache = {0};
  YlSolarPhase day_phase = yl_solar_phase_for(&wx, now, &cache);
  CHECK(day_phase.valid && !day_phase.night, "day phase valid");
  YlRulerSpan bars[YL_MAX_RAIN_SPANS];
  CHECK(yl_ruler_rain_spans(&wx, &day_phase, 16, 183, bars, YL_MAX_RAIN_SPANS) == 0, "dry ruler has 0 bars");

  // Two daytime showers (9:00-10:00 and 16:00-17:30) + one overnight shower (02:00-05:00).
  int64_t sh1_s = utc_sec(2026, 10, 31, 14, 0, 0), sh1_e = utc_sec(2026, 10, 31, 15, 0, 0);
  int64_t sh2_s = utc_sec(2026, 10, 31, 21, 0, 0), sh2_e = utc_sec(2026, 10, 31, 22, 30, 0);
  int64_t night_s = utc_sec(2026, 11, 1, 7, 0, 0), night_e = utc_sec(2026, 11, 1, 10, 0, 0);
  snprintf(csv, sizeof(csv),
           "30,-97,%lld,66,1,-18000,%lld,%lld,%lld,%lld,%lld,%lld;%lld-%lld,%lld-%lld,%lld-%lld,bad",
           (long long)(now * 1000LL),
           (long long)utc_sec(2026, 10, 31, 5, 0, 0), (long long)rise, (long long)set,
           (long long)utc_sec(2026, 11, 1, 5, 0, 0), (long long)next_rise, (long long)(set + 86400),
           (long long)sh1_s, (long long)sh1_e,
           (long long)sh2_s, (long long)sh2_e,
           (long long)night_s, (long long)night_e);
  CHECK(yl_parse_payload(csv, now, &wx) == YL_PARSE_FULL, "rain payload parses");
  CHECK(wx.rain_count == 3, "3 valid rain spans parsed (malformed skipped)");

  int n_day = yl_ruler_rain_spans(&wx, &day_phase, 16, 183, bars, YL_MAX_RAIN_SPANS);
  CHECK(n_day == 2, "two distinct daytime showers produce 2 bars");
  CHECK(bars[0].x0 > 16 && bars[0].x1 > bars[0].x0, "first shower inside ruler");
  CHECK(bars[1].x0 > bars[0].x1 + 10, "dry gap preserved between showers");
  CHECK(bars[1].x1 < 183, "second shower ends before sunset");

  // Night phase (10:15p local): only the overnight 02:00-05:00 shower maps onto the night ruler.
  YlSolarPhase night_phase = yl_solar_phase_for(&wx, utc_sec(2026, 11, 1, 3, 15, 0), &cache);
  CHECK(night_phase.valid && night_phase.night, "night phase valid");
  int n_night = yl_ruler_rain_spans(&wx, &night_phase, 16, 183, bars, YL_MAX_RAIN_SPANS);
  CHECK(n_night == 1, "one pre-dawn shower maps onto night ruler");
  CHECK(bars[0].x0 > 16 && bars[0].x1 < 183 && bars[0].x1 > bars[0].x0, "night bar inside ruler");

  // Wet all day: span extending outside [rise, set] clips cleanly to [left, right].
  wx.rain_count = 1;
  wx.rain_spans[0].start = rise - 3600;
  wx.rain_spans[0].end = set + 3600;
  int n_all = yl_ruler_rain_spans(&wx, &day_phase, 16, 183, bars, YL_MAX_RAIN_SPANS);
  CHECK(n_all == 1 && bars[0].x0 == 16 && bars[0].x1 == 183, "all-day rain spans full ruler");
}

static void test_moon_and_formatting(void) {
  CHECK(yl_moon_phase_index(utc_sec(2000, 1, 6, 18, 14, 0)) == 0, "new moon");
  CHECK(yl_moon_phase_index(utc_sec(2000, 1, 21, 4, 40, 0)) == 4, "full moon");

  char buf[16];
  yl_format_time(0, 5, false, buf, sizeof(buf));
  CHECK(strcmp(buf, "12:05") == 0, "12h midnight");
  yl_format_time(14, 9, false, buf, sizeof(buf));
  CHECK(strcmp(buf, "2:09") == 0, "12h afternoon");
  yl_format_time(7, 2, true, buf, sizeof(buf));
  CHECK(strcmp(buf, "07:02") == 0, "24h padded");

  yl_format_solar_time(0, true, 0, true, 0, 0, buf, sizeof(buf));
  CHECK(strcmp(buf, "--:--") == 0, "missing solar time");
  yl_format_solar_time(utc_sec(2026, 9, 9, 12, 0, 0), true, -18000, false, 0, 0, buf, sizeof(buf));
  CHECK(strcmp(buf, "7:00a") == 0, "12h sunrise with offset");
  yl_format_solar_time(utc_sec(2026, 9, 10, 0, 0, 0), true, -18000, false, 0, 0, buf, sizeof(buf));
  CHECK(strcmp(buf, "7:00p") == 0, "12h sunset with offset");

  // WMO code coverage.
  int valid_codes[] = {0,1,2,3,45,48,51,53,55,56,57,61,63,65,66,67,71,73,75,77,80,81,82,85,86,95,96,99};
  for (size_t i = 0; i < sizeof(valid_codes)/sizeof(valid_codes[0]); i++)
    CHECK(yl_valid_wmo_code(valid_codes[i]), "valid WMO code");
  CHECK(!yl_valid_wmo_code(-1) && !yl_valid_wmo_code(4) && !yl_valid_wmo_code(100), "invalid WMO codes");
}

static void test_all_platforms_and_layouts(void) {
  // All 4 layout geometries matching src/c/main.c:
  // 0: 144x168 (basalt/diorite/flint), 1: chalk (180x180), 2: emery (200x228), 3: gabbro (260x260)
  const struct {
    int16_t map_w, map_h, cx, cy, r;
    uint16_t max_land_bytes;
  } plats[4] = {
    { 144,  94,  72, 47, 45, 1024 },
    { 180,  96,  90, 50, 44, 1024 },
    { 200, 132, 100, 66, 64, 2048 },
    { 260, 150, 130, 78, 70, 2450 },
  };
  uint32_t mhash = yl_world_mask_hash(YL_WORLD_MASK, sizeof(YL_WORLD_MASK));
  const double origins[][2] = {
    {  0.0,    0.0 },
    { 40.0,  179.9 },
    {-40.0, -179.9 },
  };
  int64_t times[3] = {
    utc_sec(2026, 3, 20, 6, 0, 0),
    utc_sec(2026, 6, 21, 18, 0, 0),
    utc_sec(2026, 12, 21, 0, 0, 0),
  };

  for (int pi = 0; pi < 4; pi++) {
    YlGlobeGeom g;
    yl_globe_geom_init(&g, plats[pi].map_w, plats[pi].map_h, plats[pi].cx, plats[pi].cy, plats[pi].r);
    CHECK(g.land_bytes <= plats[pi].max_land_bytes, "platform land_bytes fits MAX_LAND_BYTES");

    uint8_t bits[2450], restored[2450];
    for (int oi = 0; oi < 3; oi++) {
      double olat = origins[oi][0], olon = origins[oi][1];
      yl_cache_land(&g, YL_WORLD_MASK, olon, olat, bits);

      MockPersist mp;
      memset(&mp, 0, sizeof(mp));
      CHECK(yl_land_save_chunks(&g, bits, olon, olat, mhash, 3, 10, mock_write, &mp),
            "all-platform land save succeeds");
      CHECK(mp.total_bytes + sizeof(YlPersistWx) + 8 < 2500, "all-platform persist < 2500 B");
      CHECK(yl_land_load_chunks(&g, olon, olat, mhash, 3, 10, mock_read, &mp, restored),
            "all-platform land load succeeds");
      CHECK(memcmp(bits, restored, g.land_bytes) == 0, "all-platform land round-trip exact");

      double lon0 = olon * (YL_PI / 180.0);
      double lat0 = olat * (YL_PI / 180.0);
      double sin_lat0 = sin(lat0), cos_lat0 = cos(lat0);
      for (int ti = 0; ti < 3; ti++) {
        YlSun sun = yl_sun_at(times[ti]);
        YlSunFrame sf;
        yl_sun_frame_init(&sun, lon0, sin_lat0, cos_lat0, &sf);
        for (int16_t y = g.y0; y < g.y1; y++) {
          YlScanline sl = yl_scanline_terminator(&g, &sf, y);
          if (!sl.valid) continue;
          double yn = (double)(2 * (g.cy - y) - 1) / (2.0 * (double)g.r);
          for (int16_t x = sl.x_min; x < sl.x_max; x++) {
            double xn = (double)(2 * (x - g.cx) + 1) / (2.0 * (double)g.r);
            double rr = xn * xn + yn * yn;
            double z = sqrt(rr >= 1.0 ? 0.0 : 1.0 - rr);
            double s = yn * cos_lat0 + z * sin_lat0;
            if (s > 1.0) s = 1.0; else if (s < -1.0) s = -1.0;
            double lat = asin(s) * 180.0 / YL_PI;
            double lon = (lon0 + atan2(xn, z * cos_lat0 - yn * sin_lat0)) * 180.0 / YL_PI;
            bool expected = yl_is_night_lon_lat(lon, lat, &sun);
            uint8_t got = (x < sl.c0) ? sl.n0 : (x < sl.c1 ? (uint8_t)(1 - sl.n0) : sl.n0);
            CHECK((got != 0) == expected, "all-platform scanline matches exact terminator");
          }
        }
      }
    }
  }

  // Layout clearance checks for 144x168 and Chalk battery + BT boxes (widest "100%", ~29px stacked).
  // 144x168: BATTERY_RIGHT=140, BATTERY_TOP=3, clear_y=2, clear_h=20 -> bottom-left (110, 22), globe (72,47) r=45.
  double bdx = 110.0 - 72.0, bdy = 22.0 - 47.0;
  CHECK(bdx * bdx + bdy * bdy > 45.0 * 45.0, "144x168 battery clear box avoids globe");
  // Chalk: BATTERY_RIGHT=170, BATTERY_TOP=66, clear_y=65, clear_h=20 -> top-left (140, 65), globe (90,50) r=44.
  double cdx = 140.0 - 90.0, cdy = 65.0 - 50.0;
  CHECK(cdx * cdx + cdy * cdy > 44.0 * 44.0, "Chalk battery box avoids globe");
  double crx = 170.0 - 90.0, cry = 66.0 - 90.0;
  CHECK(crx * crx + cry * cry <= 90.0 * 90.0, "Chalk battery box inside round screen");
}

static void test_dst_transitions_and_robustness(void) {
  // DST Fall-Back day in America/Chicago (2026-11-01: CDT -18000 -> CST -21600 at 02:00 local).
  // Fetched at 10:00 AM CST (16:00Z): daily.time entries are local midnights (Oct 31 05Z, Nov 1 05Z, Nov 2 06Z).
  int64_t now_fb = utc_sec(2026, 11, 1, 16, 0, 0);
  int64_t t_oct31 = utc_sec(2026, 10, 31, 5, 0, 0);
  int64_t t_nov01 = utc_sec(2026, 11,  1, 5, 0, 0);
  int64_t t_nov02 = utc_sec(2026, 11,  2, 6, 0, 0);
  int64_t sr_oct31 = utc_sec(2026, 10, 31, 12, 44, 0), ss_oct31 = utc_sec(2026, 10, 31, 23, 44, 0);
  int64_t sr_nov01 = utc_sec(2026, 11,  1, 12, 45, 0), ss_nov01 = utc_sec(2026, 11,  1, 23, 43, 0);
  int64_t sr_nov02 = utc_sec(2026, 11,  2, 12, 46, 0), ss_nov02 = utc_sec(2026, 11,  2, 23, 42, 0);
  char csv[384];
  snprintf(csv, sizeof(csv),
           "30,-97,%lld,68,0,-21600,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld",
           (long long)(now_fb * 1000LL),
           (long long)t_oct31, (long long)sr_oct31, (long long)ss_oct31,
           (long long)t_nov01, (long long)sr_nov01, (long long)ss_nov01,
           (long long)t_nov02, (long long)sr_nov02, (long long)ss_nov02);
  YlPersistWx wx;
  CHECK(yl_parse_payload(csv, now_fb, &wx) == YL_PARSE_FULL, "DST fall-back payload parses");
  CHECK(wx.solar_count == 3, "DST fall-back keeps all 3 days (yesterday not dropped)");
  CHECK(wx.solar_days[1].day == wx.solar_days[0].day + 1, "Oct 31 -> Nov 1 consecutive day index");
  CHECK(wx.solar_days[2].day == wx.solar_days[1].day + 1, "Nov 1 -> Nov 2 consecutive day index");

  YlComputedSolarCache cache = {0};
  // Pre-dawn night on Nov 1 (06:00Z) and post-sunset night on Nov 1 (03:00Z Nov 2) must use API solar days.
  YlSolarPhase p_pre = yl_solar_phase_for(&wx, utc_sec(2026, 11, 1, 6, 0, 0), &cache);
  CHECK(p_pre.valid && p_pre.night && p_pre.start == ss_oct31 && p_pre.end == sr_nov01,
        "DST fall-back pre-dawn night uses Oct 31 sunset -> Nov 1 sunrise");
  YlSolarPhase p_post = yl_solar_phase_for(&wx, utc_sec(2026, 11, 2, 3, 0, 0), &cache);
  CHECK(p_post.valid && p_post.night && p_post.start == ss_nov01 && p_post.end == sr_nov02,
        "DST fall-back post-sunset night uses Nov 1 sunset -> Nov 2 sunrise");

  // DST Spring-Forward day (2026-03-08: CST -21600 -> CDT -18000).
  int64_t now_sf = utc_sec(2026, 3, 8, 16, 0, 0);
  snprintf(csv, sizeof(csv),
           "30,-97,%lld,72,0,-18000,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld",
           (long long)(now_sf * 1000LL),
           (long long)utc_sec(2026, 3, 7, 6, 0, 0), (long long)utc_sec(2026, 3, 7, 12, 50, 0), (long long)utc_sec(2026, 3, 8, 0, 33, 0),
           (long long)utc_sec(2026, 3, 8, 6, 0, 0), (long long)utc_sec(2026, 3, 8, 12, 49, 0), (long long)utc_sec(2026, 3, 9, 0, 34, 0),
           (long long)utc_sec(2026, 3, 9, 5, 0, 0), (long long)utc_sec(2026, 3, 9, 12, 48, 0), (long long)utc_sec(2026, 3, 10, 0, 35, 0));
  CHECK(yl_parse_payload(csv, now_sf, &wx) == YL_PARSE_FULL, "DST spring-forward payload parses");
  CHECK(wx.solar_count == 3, "DST spring-forward keeps all 3 days");
  CHECK(wx.solar_days[1].day == wx.solar_days[0].day + 1 &&
        wx.solar_days[2].day == wx.solar_days[1].day + 1, "DST spring-forward consecutive day indices");

  // Adversarial CSV inputs: overflow, huge floats, out-of-range offsets, unsorted rain spans.
  CHECK(yl_parse_payload("30,-97,99999999999999999999999999,70,0,0", now_fb, &wx) == YL_PARSE_FULL,
        "overflowing timestamp falls back cleanly");
  CHECK(wx.has_stamp == 0 && wx.updated_at == now_fb, "overflowing timestamp uses now_sec");
  CHECK(yl_parse_payload("30,-97,1000,1e20,0,0", now_fb, &wx) == YL_PARSE_LOC_ONLY,
        "huge temperature rejected without UB");
  CHECK(yl_parse_payload("30,-97,1000,70,1e30,0", now_fb, &wx) == YL_PARSE_LOC_ONLY,
        "huge weather code rejected without UB");
  CHECK(yl_parse_payload("30,-97,1000,70,0,9999999", now_fb, &wx) == YL_PARSE_FULL && wx.utc_offset == 0,
        "out-of-range utc_offset ignored safely");
  CHECK(yl_parse_payload("1e500,0", now_fb, &wx) == YL_PARSE_ERROR, "infinite lat rejected");

  // Unsorted rain spans are sorted on parse so earlier spans are never dropped on the ruler.
  snprintf(csv, sizeof(csv),
           "30,-97,%lld,68,1,-21600,%lld,%lld,%lld;%lld-%lld,%lld-%lld,bad,%lld-%lld",
           (long long)(now_fb * 1000LL),
           (long long)t_nov01, (long long)sr_nov01, (long long)ss_nov01,
           (long long)(sr_nov01 + 25000), (long long)(sr_nov01 + 28600),
           (long long)(sr_nov01 + 3600),  (long long)(sr_nov01 + 7200),
           (long long)(sr_nov01 + 100),   (long long)(sr_nov01 + 100));
  CHECK(yl_parse_payload(csv, now_fb, &wx) == YL_PARSE_FULL, "unsorted rain payload parses");
  CHECK(wx.rain_count == 2 && wx.rain_spans[0].start < wx.rain_spans[1].start,
        "rain spans sorted ascending and zero-width ignored");
  YlSolarPhase day_p = yl_solar_phase_for(&wx, now_fb, &cache);
  YlRulerSpan bars[YL_MAX_RAIN_SPANS];
  CHECK(yl_ruler_rain_spans(&wx, &day_p, 16, 183, bars, YL_MAX_RAIN_SPANS) == 2,
        "both unsorted rain spans render on ruler");

  // Exact pole coordinates must not produce NaN or crash.
  YlSolarDay np = yl_computed_solar_day(20750, 90.0, 0.0);
  YlSolarDay sp = yl_computed_solar_day(20750, -90.0, 0.0);
  CHECK(np.sunrise == 0 && np.sunset == 0 && sp.sunrise == 0 && sp.sunset == 0,
        "exact poles return no sunrise/sunset cleanly");

  // Persist validation catches corrupted flash blobs.
  CHECK(yl_persist_wx_valid(&wx), "valid persisted wx accepted");
  YlPersistWx bad = wx; bad.version = 99;
  CHECK(!yl_persist_wx_valid(&bad), "wrong persist version rejected");
  bad = wx; bad.solar_count = 9;
  CHECK(!yl_persist_wx_valid(&bad), "solar_count > 4 rejected");
  bad = wx; bad.rain_count = 99;
  CHECK(!yl_persist_wx_valid(&bad), "rain_count > 8 rejected");
  bad = wx; bad.lat = NAN;
  CHECK(!yl_persist_wx_valid(&bad), "NaN lat rejected");
  bad = wx; bad.lon = 200.0f;
  CHECK(!yl_persist_wx_valid(&bad), "out-of-range lon rejected");
  bad = wx; bad.code = 42;
  CHECK(!yl_persist_wx_valid(&bad), "invalid WMO code rejected");
  bad = wx; bad.temp = 500;
  CHECK(!yl_persist_wx_valid(&bad), "absurd temp rejected");
  bad = wx; bad.utc_offset = 100000;
  CHECK(!yl_persist_wx_valid(&bad), "absurd utc_offset rejected");
}

int main(void) {
  test_solar_math();
  test_scanline_terminator_exact();
  test_land_cache_accuracy();
  test_land_persist_chunks();
  test_moon_sublunar_ephemeris();
  test_battery();
  test_stars();
  test_payload_and_solar_phases();
  test_rain_on_solar_ruler();
  test_moon_and_formatting();
  test_all_platforms_and_layouts();
  test_dst_transitions_and_robustness();
  printf("all C core assertions passed\n");
  return 0;
}
