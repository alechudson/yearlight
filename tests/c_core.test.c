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
  CHECK(geoms[0].land_bytes == 512, "Emery land_bytes is 512");
  CHECK(geoms[1].land_bytes == 613, "Gabbro land_bytes is 613");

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
      for (int16_t y = g->y0; y < g->y1; y += 2) {
        YlScanline sl = yl_scanline_terminator(g, &sf, y);
        if (!sl.valid) continue;
        CHECK(sl.x_min >= g->x0 && sl.x_max <= g->x1 && sl.x_min < sl.x_max, "scanline bounds");
        double yn = (double)(g->cy - (y + 1)) / (double)g->r;
        for (int16_t x = sl.x_min; x < sl.x_max; x += 2) {
          double xn = (double)(x + 1 - g->cx) / (double)g->r;
          double rr = xn * xn + yn * yn;
          CHECK(rr <= 1.0 + 1e-9, "sample on disc");
          double z = sqrt(rr >= 1.0 ? 0.0 : 1.0 - rr);
          double s = yn * cos_lat0 + z * sin_lat0;
          if (s > 1.0) s = 1.0; else if (s < -1.0) s = -1.0;
          double lat = asin(s) * 180.0 / YL_PI;
          double lon = (lon0 + atan2(xn, z * cos_lat0 - yn * sin_lat0)) * 180.0 / YL_PI;
          bool expected = yl_is_night_lon_lat(lon, lat, &sun);
          uint8_t got = (x < sl.c0) ? sl.n0 : (x < sl.c1 ? (uint8_t)(1 - sl.n0) : sl.n0);
          CHECK((got != 0) == expected, "quadratic scanline matches exact is_night_lon_lat");
        }
      }
    }
  }
}

static void test_land_cache(void) {
  YlGlobeGeom g;
  yl_globe_geom_init(&g, 200, 132, 100, 66, 64);
  uint8_t bits[640];

  // Center on Austin, TX (30, -97): center sample must be land.
  double lon0 = -97.0 * (YL_PI / 180.0);
  double lat0 = 30.0 * (YL_PI / 180.0);
  yl_cache_land(&g, YL_WORLD_MASK, lon0, sin(lat0), cos(lat0), bits);
  int32_t cx_i = ((g.cy - g.y0) >> 1) * g.sample_w + ((g.cx - g.x0) >> 1);
  CHECK(((bits[cx_i >> 3] >> (cx_i & 7)) & 1) == 1, "Austin center is land");

  // Center on mid-Pacific (0, -140): center sample must be ocean.
  lon0 = -140.0 * (YL_PI / 180.0);
  lat0 = 0.0;
  yl_cache_land(&g, YL_WORLD_MASK, lon0, sin(lat0), cos(lat0), bits);
  CHECK(((bits[cx_i >> 3] >> (cx_i & 7)) & 1) == 0, "mid-Pacific center is ocean");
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

int main(void) {
  test_solar_math();
  test_scanline_terminator_exact();
  test_land_cache();
  test_stars();
  test_payload_and_solar_phases();
  test_moon_and_formatting();
  printf("all C core assertions passed\n");
  return 0;
}
