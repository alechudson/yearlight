#include "yearlight_core.h"
#include "assets.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

// sin(-0.833 deg): NOAA apparent sunrise (refraction + solar radius).
#define YL_NIGHT_SIN (-0.014538077865225484)
#define YL_RAD (M_PI / 180.0)
#define YL_HALF_PI (M_PI * 0.5)

static double js_mod(double a, double b) {
  double r = fmod(a, b);
  return r;
}

static int64_t floor_div_i64(int64_t a, int64_t b) {
  int64_t q = a / b;
  int64_t r = a % b;
  if (r < 0)
    q -= 1;
  return q;
}

void yl_globe_geom_init(YlGlobeGeom *g, int16_t map_w, int16_t map_h, int16_t cx, int16_t cy, int16_t r) {
  g->map_w = map_w;
  g->map_h = map_h;
  g->cx = cx;
  g->cy = cy;
  g->r = r;
  int16_t x0 = (cx - r) & ~1;
  if (x0 < 0) x0 = 0;
  int16_t x1 = ((cx + r - 1) & ~1);
  if (x1 > map_w - 2) x1 = map_w - 2;
  x1 += 2;
  int16_t y0 = (cy - r) & ~1;
  if (y0 < 0) y0 = 0;
  int16_t y1 = ((cy + r - 1) & ~1);
  if (y1 > map_h - 2) y1 = map_h - 2;
  y1 += 2;
  g->x0 = x0;
  g->x1 = x1;
  g->y0 = y0;
  g->y1 = y1;
  g->sample_w = (x1 - x0) >> 1;
  int32_t sample_h = (y1 - y0) >> 1;
  g->land_bytes = (uint16_t)((g->sample_w * sample_h + 7) >> 3);
}

void yl_view_origin(bool has_loc, double lat, double lon, double *out_lat, double *out_lon) {
  if (has_loc) {
    if (lat > YL_GLOBE_TILT_MAX)
      lat = YL_GLOBE_TILT_MAX;
    else if (lat < -YL_GLOBE_TILT_MAX)
      lat = -YL_GLOBE_TILT_MAX;
    *out_lat = lat;
    *out_lon = lon;
  } else {
    *out_lat = 15.0;
    *out_lon = -90.0;
  }
}

YlSun yl_sun_at(int64_t unix_sec) {
  // Low-precision solar coordinates (Astronomical Almanac): ~0.01 deg in
  // declination and a few seconds of equation of time, no drift across years.
  double n = (double)unix_sec / 86400.0 - 10957.5;
  double mean = js_mod(280.460 + 0.9856474 * n, 360.0);
  double g = (357.528 + 0.9856003 * n) * YL_RAD;
  double lambda = (mean + 1.915 * sin(g) + 0.020 * sin(2.0 * g)) * YL_RAD;
  double tilt = (23.439 - 0.0000004 * n) * YL_RAD;
  double ra = atan2(cos(tilt) * sin(lambda), cos(lambda)) / YL_RAD;
  double diff = js_mod(mean - ra, 360.0);
  double wrapped = js_mod(diff + 540.0, 360.0);
  if (wrapped < 0.0)
    wrapped += 360.0;
  double equation = 4.0 * (wrapped - 180.0);
  double declination = asin(sin(tilt) * sin(lambda));
  int64_t sec_in_day = unix_sec % 86400;
  if (sec_in_day < 0)
    sec_in_day += 86400;
  double minutes = (double)sec_in_day / 60.0;
  double x = 2.0 * M_PI - (minutes + equation) * M_PI / 720.0;
  double y = -declination;
  YlSun s;
  s.sin_x = sin(x);
  s.cos_x = cos(x);
  s.sin_y = sin(y);
  s.cos_y = cos(y);
  s.lon = x * 180.0 / M_PI - 180.0;
  s.lat = declination * 180.0 / M_PI;
  return s;
}

bool yl_is_night_lon_lat(double lon, double lat, const YlSun *sun) {
  double x_a = (lon + 180.0) * YL_RAD;
  double lat_r = lat * YL_RAD;
  return (sun->sin_y * sin(-lat_r) +
          sun->cos_y * cos(lat_r) * (sun->cos_x * cos(x_a) + sun->sin_x * sin(x_a))) < YL_NIGHT_SIN;
}

YlPoint yl_project_globe(const YlGlobeGeom *g, double lon, double lat,
                         double lon0, double sin_lat0, double cos_lat0) {
  double lat_r = lat * YL_RAD;
  double dlon = lon * YL_RAD - lon0;
  double sin_lat = sin(lat_r);
  double cos_lat = cos(lat_r);
  YlPoint p = { 0, 0, false };
  if (sin_lat0 * sin_lat + cos_lat0 * cos_lat * cos(dlon) < 0.0)
    return p;
  p.visible = true;
  p.x = (int16_t)(g->cx + g->r * cos_lat * sin(dlon));
  p.y = (int16_t)(g->cy - g->r * (cos_lat0 * sin_lat - sin_lat0 * cos_lat * cos(dlon)));
  return p;
}

void yl_cache_land(const YlGlobeGeom *g, const uint8_t *world_mask,
                   double lon0, double sin_lat0, double cos_lat0, uint8_t *land_bits) {
  memset(land_bits, 0, g->land_bytes);
  const double inv_r = 1.0 / (double)g->r;
  const double rad_to_mx = (double)YL_MASK_W / (2.0 * M_PI);
  const double rad_to_my = (double)YL_MASK_H / M_PI;
  const double lon_off = lon0 + M_PI;

  for (int16_t y = g->y0; y < g->y1; y += 2) {
    double yn = (double)(g->cy - (y + 1)) * inv_r;
    double yy = yn * yn;
    if (yy > 1.0)
      continue;
    double max_dx = sqrt(1.0 - yy) * (double)g->r;
    int16_t x_start = ((int16_t)floor((double)g->cx - 1.0 - max_dx)) & ~1;
    if (x_start < g->x0) x_start = g->x0;
    int16_t x_end = ((int16_t)ceil((double)g->cx - 1.0 + max_dx) + 2) & ~1;
    if (x_end > g->x1) x_end = g->x1;
    int32_t row = ((y - g->y0) >> 1) * g->sample_w;
    double yn_cos = yn * cos_lat0;
    double yn_sin = yn * sin_lat0;
    for (int16_t x = x_start; x < x_end; x += 2) {
      double xn = (double)(x + 1 - g->cx) * inv_r;
      double rr = xn * xn + yy;
      if (rr > 1.0)
        continue;
      double z = sqrt(1.0 - rr);
      double s = yn_cos + z * sin_lat0;
      if (s > 1.0) s = 1.0;
      else if (s < -1.0) s = -1.0;
      int my = (int)((YL_HALF_PI - asin(s)) * rad_to_my);
      if (my < 0) my = 0;
      else if (my >= YL_MASK_H) my = YL_MASK_H - 1;
      int mx = ((int)floor((lon_off + atan2(xn, z * cos_lat0 - yn_sin)) * rad_to_mx)) % YL_MASK_W;
      if (mx < 0) mx += YL_MASK_W;
      int mi = my * YL_MASK_W + mx;
      if ((world_mask[mi >> 3] >> (mi & 7)) & 1) {
        int32_t idx = row + ((x - g->x0) >> 1);
        land_bits[idx >> 3] |= (uint8_t)(1u << (idx & 7));
      }
    }
  }
}

void yl_sun_frame_init(const YlSun *sun, double lon0, double sin_lat0, double cos_lat0, YlSunFrame *out) {
  double sin_lon0 = sin(lon0);
  double cos_lon0 = cos(lon0);
  double sun_x = -sun->cos_y * sun->cos_x;
  double sun_y = -sun->cos_y * sun->sin_x;
  double sun_z = -sun->sin_y;
  double a = sun_x * cos_lon0 + sun_y * sin_lon0;
  out->vx = sun_y * cos_lon0 - sun_x * sin_lon0;
  out->vy = sun_z * cos_lat0 - a * sin_lat0;
  out->vz = a * cos_lat0 + sun_z * sin_lat0;
  out->vz2 = out->vz * out->vz;
  out->A = out->vx * out->vx + out->vz2;
}

static uint8_t is_sample_night(const YlGlobeGeom *g, int16_t x, double c, double row_base,
                               const YlSunFrame *sf) {
  double xn = (double)(x + 1 - g->cx) / (double)g->r;
  double d = row_base - sf->vx * xn;
  double z2 = c - xn * xn;
  if (sf->vz >= 0.0)
    return (d > 0.0 && sf->vz2 * z2 < d * d) ? 1 : 0;
  return (d > 0.0 || (d < 0.0 ? sf->vz2 * z2 > d * d : z2 > 0.0)) ? 1 : 0;
}

YlScanline yl_scanline_terminator(const YlGlobeGeom *g, const YlSunFrame *sf, int16_t y) {
  YlScanline out = { 0, 0, 0, 0, 0, false };
  double yn = (double)(g->cy - (y + 1)) / (double)g->r;
  double c = 1.0 - yn * yn;
  if (c < 0.0)
    return out;
  double half = sqrt(c);
  double max_dx = half * (double)g->r;
  int16_t x_min = ((int16_t)floor((double)g->cx - 1.0 - max_dx)) & ~1;
  if (x_min < g->x0) x_min = g->x0;
  while (x_min < g->x1) {
    double xn = (double)(x_min + 1 - g->cx) / (double)g->r;
    if (xn * xn <= c)
      break;
    x_min += 2;
  }
  int16_t x_max = ((int16_t)ceil((double)g->cx - 1.0 + max_dx) + 2) & ~1;
  if (x_max > g->x1) x_max = g->x1;
  while (x_max > x_min) {
    double xn = (double)(x_max - 1 - g->cx) / (double)g->r;
    if (xn * xn <= c)
      break;
    x_max -= 2;
  }
  if (x_min >= x_max)
    return out;

  double row_base = YL_NIGHT_SIN - sf->vy * yn;
  uint8_t n0 = is_sample_night(g, x_min, c, row_base, sf);
  int16_t c0 = x_max;
  int16_t c1 = x_max;

  if (sf->A > 0.0) {
    double D = sf->A * c - row_base * row_base;
    if (D >= 0.0) {
      double B = row_base * sf->vx;
      double s = fabs(sf->vz) * sqrt(D);
      uint8_t n_cur = n0;
      int16_t prev = x_min;
      int roots = s > 0.0 ? 2 : 1;
      for (int k = 0; k < roots; k++) {
        double r = (k == 0 ? B - s : B + s) / sf->A;
        if (r < -half || r > half)
          continue;
        double rhs = row_base - sf->vx * r;
        if (sf->vz != 0.0 && (sf->vz > 0.0 ? rhs < -1e-12 : rhs > 1e-12))
          continue;
        int16_t rx = ((int16_t)floor((double)g->cx - 1.0 + r * (double)g->r)) & ~1;
        int16_t p = rx - 2;
        if (p < prev) p = prev;
        int16_t hi = rx + 6;
        if (hi > x_max) hi = x_max;
        while (p < hi && is_sample_night(g, p, c, row_base, sf) == n_cur)
          p += 2;
        if (p < hi && p > prev) {
          if (c0 == x_max)
            c0 = p;
          else
            c1 = p;
          n_cur = 1 - n_cur;
          prev = p;
        }
      }
    }
  }

  out.x_min = x_min;
  out.x_max = x_max;
  out.c0 = c0;
  out.c1 = c1;
  out.n0 = n0;
  out.valid = true;
  return out;
}

YlSolarDay yl_computed_solar_day(int32_t k, double lat, double lon) {
  double t = ((double)k + 0.5 - lon / 360.0) * 86400.0;
  YlSun sun = yl_sun_at((int64_t)llround(t));
  double dlon = fmod(sun.lon - lon + 540.0, 360.0);
  if (dlon < 0.0) dlon += 360.0;
  t += (dlon - 180.0) * 240.0;
  sun = yl_sun_at((int64_t)llround(t));
  double lat_r = lat * YL_RAD;
  double dec_r = sun.lat * YL_RAD;
  double cos_h = (YL_NIGHT_SIN - sin(lat_r) * sin(dec_r)) / (cos(lat_r) * cos(dec_r));
  YlSolarDay out = { k, 0, 0 };
  if (!(cos_h >= -1.0 && cos_h <= 1.0))
    return out;
  double half = acos(cos_h) / M_PI * 43200.0;
  out.sunrise = (int64_t)llround(t - half);
  out.sunset = (int64_t)llround(t + half);
  return out;
}

YlSolarPhase yl_solar_phase_in(const YlSolarDay *days, uint8_t count, int64_t now_sec) {
  YlSolarPhase out = { false, false, 0, 0, false, 0 };
  for (uint8_t i = 0; i < count; i++) {
    const YlSolarDay *day = &days[i];
    if (day->sunrise > 0 && day->sunset > 0 && day->sunrise <= now_sec && now_sec < day->sunset) {
      out.valid = true;
      out.night = false;
      out.start = day->sunrise;
      out.end = day->sunset;
      return out;
    }
    if (i + 1 < count) {
      const YlSolarDay *next = &days[i + 1];
      if (next->day == day->day + 1 && day->sunset > 0 && next->sunrise > 0 &&
          day->sunset <= now_sec && now_sec < next->sunrise) {
        out.valid = true;
        out.night = true;
        out.start = day->sunset;
        out.end = next->sunrise;
        return out;
      }
    }
  }
  return out;
}

YlSolarPhase yl_solar_phase_for(const YlPersistWx *wx, int64_t now_sec, YlComputedSolarCache *cache) {
  YlSolarPhase phase = { false, false, 0, 0, false, 0 };
  if (wx->has_weather && wx->solar_count > 0) {
    phase = yl_solar_phase_in(wx->solar_days, wx->solar_count, now_sec);
    if (phase.valid) {
      phase.has_offset = true;
      phase.utc_offset = wx->utc_offset;
      return phase;
    }
  }
  if (wx->has_loc) {
    int32_t k = (int32_t)floor((double)now_sec / 86400.0 + (double)wx->lon / 360.0);
    if (!cache->valid || cache->k != k || cache->lat != wx->lat || cache->lon != wx->lon) {
      cache->days[0] = yl_computed_solar_day(k - 1, wx->lat, wx->lon);
      cache->days[1] = yl_computed_solar_day(k, wx->lat, wx->lon);
      cache->days[2] = yl_computed_solar_day(k + 1, wx->lat, wx->lon);
      cache->k = k;
      cache->lat = wx->lat;
      cache->lon = wx->lon;
      cache->valid = true;
    }
    phase = yl_solar_phase_in(cache->days, 3, now_sec);
    if (phase.valid) {
      phase.has_offset = wx->has_weather != 0;
      phase.utc_offset = wx->has_weather ? wx->utc_offset : 0;
    }
  }
  return phase;
}

bool yl_valid_wmo_code(int code) {
  switch (code) {
    case 0:
    case 1: case 2: case 3:
    case 45: case 48:
    case 51: case 53: case 55: case 56: case 57:
    case 61: case 63: case 65: case 66: case 67:
    case 71: case 73: case 75: case 77: case 85: case 86:
    case 80: case 81: case 82:
    case 95: case 96: case 99:
      return true;
    default:
      return false;
  }
}

YlIconMood yl_icon_mood(const YlPersistWx *wx, int64_t now_sec, const YlSolarPhase *phase) {
  if (!wx->has_weather)
    return YL_ICON_NONE;
  switch (wx->code) {
    case 0: {
      bool night;
      if (phase && phase->valid)
        night = phase->night;
      else {
        YlSun sun = yl_sun_at(now_sec);
        night = yl_is_night_lon_lat(wx->lon, wx->lat, &sun);
      }
      return night ? YL_ICON_MOON : YL_ICON_CLEAR;
    }
    case 1: case 2: case 3:
      return YL_ICON_CLOUD;
    case 45: case 48:
      return YL_ICON_FOG;
    case 51: case 53: case 55: case 56: case 57:
    case 61: case 63: case 65: case 66: case 67:
    case 80: case 81: case 82:
      return YL_ICON_RAIN;
    case 71: case 73: case 75: case 77: case 85: case 86:
      return YL_ICON_SNOW;
    case 95: case 96: case 99:
      return YL_ICON_STORM;
    default:
      return YL_ICON_NONE;
  }
}

int yl_moon_phase_index(int64_t unix_sec) {
  // Meeus, Astronomical Algorithms: new moon JDE 2451550.1, synodic month.
  double jd = (double)unix_sec / 86400.0 + 2440587.5;
  double phase = (jd - 2451550.1) / 29.530588853;
  phase -= floor(phase);
  int idx = (int)floor(phase * 8.0 + 0.5);
  return idx % 8;
}

bool yl_is_leap_year(int year) {
  return (year % 4 == 0 && year % 100 != 0) || (year % 400 == 0);
}

int yl_lit_star_count(int yday_0_based) {
  int n = yday_0_based + 1;
  if (n < 1) n = 1;
  if (n > YL_STAR_N) n = YL_STAR_N;
  return n;
}

bool yl_is_season_star(int index, int year) {
  int leap = yl_is_leap_year(year) ? 1 : 0;
  int day = index + 1;
  return day == 79 + leap || day == 172 + leap || day == 265 + leap || day == 355 + leap;
}

// Strict ASCII decimal number parser (no locale, no newlib strtod bloat).
static bool parse_double_slice(const char *s, size_t len, double *out) {
  if (len == 0)
    return false;
  size_t i = 0;
  bool neg = false;
  if (s[i] == '-') { neg = true; i++; }
  else if (s[i] == '+') { i++; }
  if (i >= len)
    return false;
  double val = 0.0;
  bool digits = false;
  while (i < len && s[i] >= '0' && s[i] <= '9') {
    val = val * 10.0 + (double)(s[i] - '0');
    digits = true;
    i++;
  }
  if (i < len && s[i] == '.') {
    i++;
    double scale = 0.1;
    while (i < len && s[i] >= '0' && s[i] <= '9') {
      val += (double)(s[i] - '0') * scale;
      scale *= 0.1;
      digits = true;
      i++;
    }
  }
  if (!digits)
    return false;
  if (i < len && (s[i] == 'e' || s[i] == 'E')) {
    i++;
    bool eneg = false;
    if (i < len && s[i] == '-') { eneg = true; i++; }
    else if (i < len && s[i] == '+') { i++; }
    if (i >= len || s[i] < '0' || s[i] > '9')
      return false;
    int exp = 0;
    while (i < len && s[i] >= '0' && s[i] <= '9') {
      if (exp < 1000) exp = exp * 10 + (s[i] - '0');
      i++;
    }
    double p = 1.0;
    for (int k = 0; k < exp && k < 308; k++) p *= 10.0;
    val = eneg ? val / p : val * p;
  }
  if (i != len || !isfinite(val))
    return false;
  *out = neg ? -val : val;
  return true;
}

static bool parse_i64_slice(const char *s, size_t len, int64_t *out) {
  if (len == 0)
    return false;
  size_t i = 0;
  bool neg = false;
  if (s[i] == '-') { neg = true; i++; }
  else if (s[i] == '+') { i++; }
  if (i >= len)
    return false;
  uint64_t val = 0;
  while (i < len) {
    if (s[i] < '0' || s[i] > '9')
      return false;
    val = val * 10 + (uint64_t)(s[i] - '0');
    i++;
  }
  *out = neg ? -(int64_t)val : (int64_t)val;
  return true;
}

typedef struct {
  const char *ptr;
  size_t len;
} CsvField;

static int split_csv(const char *csv, CsvField *fields, int max_fields) {
  int count = 0;
  const char *p = csv;
  while (count < max_fields) {
    const char *comma = strchr(p, ',');
    if (comma) {
      fields[count].ptr = p;
      fields[count].len = (size_t)(comma - p);
      count++;
      p = comma + 1;
    } else {
      fields[count].ptr = p;
      fields[count].len = strlen(p);
      count++;
      break;
    }
  }
  return count;
}

YlParseResult yl_parse_payload(const char *csv, int64_t now_sec, YlPersistWx *out) {
  if (!csv || !csv[0])
    return YL_PARSE_ERROR;
  CsvField fields[24];
  int n = split_csv(csv, fields, 24);
  if (n < 2)
    return YL_PARSE_ERROR;

  double lat = 0.0, lon = 0.0;
  if (!parse_double_slice(fields[0].ptr, fields[0].len, &lat) ||
      !parse_double_slice(fields[1].ptr, fields[1].len, &lon))
    return YL_PARSE_ERROR;
  if (fabs(lat) > 90.0 || fabs(lon) > 180.0)
    return YL_PARSE_ERROR;

  memset(out, 0, sizeof(*out));
  out->version = YL_PERSIST_VERSION;
  out->has_loc = 1;
  out->lat = (float)lat;
  out->lon = (float)lon;

  if (n < 5)
    return YL_PARSE_LOC_ONLY;

  double temp_d = 0.0, code_d = 0.0;
  if (!parse_double_slice(fields[3].ptr, fields[3].len, &temp_d) ||
      !parse_double_slice(fields[4].ptr, fields[4].len, &code_d))
    return YL_PARSE_LOC_ONLY;

  int code = (int)code_d;
  if ((double)code != code_d || !yl_valid_wmo_code(code))
    return YL_PARSE_LOC_ONLY;

  int32_t offset = 0;
  if (n >= 6) {
    int64_t off64 = 0;
    if (parse_i64_slice(fields[5].ptr, fields[5].len, &off64))
      offset = (int32_t)off64;
  }

  int64_t today = floor_div_i64(now_sec + offset, 86400);
  uint8_t solar_count = 0;
  for (int i = 6; i < n && solar_count < 4; i += 3) {
    int64_t t_sec = 0;
    if (!parse_i64_slice(fields[i].ptr, fields[i].len, &t_sec))
      continue;
    int64_t stamp = floor_div_i64(t_sec + offset, 86400);
    if (stamp < today - 1)
      continue;
    int64_t sr = 0, ss = 0;
    if (i + 1 < n && parse_i64_slice(fields[i + 1].ptr, fields[i + 1].len, &sr) && sr > 0)
      out->solar_days[solar_count].sunrise = sr;
    if (i + 2 < n && parse_i64_slice(fields[i + 2].ptr, fields[i + 2].len, &ss) && ss > 0)
      out->solar_days[solar_count].sunset = ss;
    out->solar_days[solar_count].day = (int32_t)stamp;
    solar_count++;
  }

  out->has_weather = 1;
  out->temp = (int16_t)floor(temp_d + 0.5);
  out->code = (int16_t)code;
  out->utc_offset = offset;
  out->solar_count = solar_count;

  int64_t fetched_raw = 0;
  if (parse_i64_slice(fields[2].ptr, fields[2].len, &fetched_raw) && fetched_raw > 0) {
    out->has_stamp = 1;
    // pkjs sends updatedAt in Unix milliseconds (> 1e11); accept seconds too.
    out->updated_at = fetched_raw > 100000000000LL ? (fetched_raw / 1000) : fetched_raw;
  } else {
    out->has_stamp = 0;
    out->updated_at = now_sec;
  }
  return YL_PARSE_FULL;
}

void yl_unix_to_hms(int64_t unix_sec, int *out_hour, int *out_min) {
  int64_t sec_in_day = unix_sec % 86400;
  if (sec_in_day < 0)
    sec_in_day += 86400;
  *out_hour = (int)(sec_in_day / 3600);
  *out_min = (int)((sec_in_day % 3600) / 60);
}

void yl_format_time(int hour, int minute, bool is_24h, char *buf, size_t buf_size) {
  if (!is_24h) {
    int h12 = hour % 12;
    if (h12 == 0) h12 = 12;
    snprintf(buf, buf_size, "%d:%02d", h12, minute);
  } else {
    snprintf(buf, buf_size, "%02d:%02d", hour, minute);
  }
}

void yl_format_solar_time(int64_t unix_sec, bool has_offset, int32_t utc_offset,
                          bool is_24h, int local_hour, int local_min, char *buf, size_t buf_size) {
  if (unix_sec <= 0) {
    snprintf(buf, buf_size, "--:--");
    return;
  }
  int hour, minute;
  if (has_offset) {
    yl_unix_to_hms(unix_sec + utc_offset, &hour, &minute);
  } else {
    hour = local_hour;
    minute = local_min;
  }
  if (!is_24h) {
    int h12 = hour % 12;
    if (h12 == 0) h12 = 12;
    snprintf(buf, buf_size, "%d:%02d%c", h12, minute, hour < 12 ? 'a' : 'p');
  } else {
    snprintf(buf, buf_size, "%02d:%02d", hour, minute);
  }
}
