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

// Minimax polynomial coefficients for atan on [0, 1] in binary turns (2^32 = 360 deg),
// Abramowitz & Stegun 4.4.49 (error < 1e-5 rad).
static const int64_t YL_ATAN_K[5] = {
  683473678LL, -225781269LL, 123138132LL, -58193963LL, 14242151LL
};

// Cached sine of each world-mask row's top edge latitude in 1/256 px units.
static int32_t s_lat_edge[YL_MASK_H + 1];
static int16_t s_lat_edge_r = 0;

static double js_mod(double a, double b) {
  return fmod(a, b);
}

static int64_t floor_div_i64(int64_t a, int64_t b) {
  int64_t q = a / b;
  int64_t r = a % b;
  if (r < 0)
    q -= 1;
  return q;
}

static uint32_t isqrt32(uint32_t n) {
  uint32_t root = 0;
  uint32_t bit = 1u << 30;
  while (bit > n)
    bit >>= 2;
  while (bit) {
    if (n >= root + bit) {
      n -= root + bit;
      root = (root >> 1) + bit;
    } else {
      root >>= 1;
    }
    bit >>= 2;
  }
  return root;
}

// atan2(y, x) in binary turns, for |x|, |y| < 2^15.
static uint32_t atan2_turn(int32_t y, int32_t x) {
  if (x == 0 && y == 0)
    return 0;
  const uint32_t ax = (uint32_t)(x < 0 ? -x : x);
  const uint32_t ay = (uint32_t)(y < 0 ? -y : y);
  const bool steep = ay > ax;
  const int64_t z = ((int64_t)(steep ? ax : ay) << 16) / (int64_t)(steep ? ay : ax);
  const int64_t z2 = (z * z) >> 16;
  int64_t p = YL_ATAN_K[4];
  for (int k = 3; k >= 0; k--)
    p = YL_ATAN_K[k] + ((p * z2) >> 16);
  uint32_t a = (uint32_t)((p * z) >> 16);
  if (steep)
    a = (1u << 30) - a;
  if (x < 0)
    a = (1u << 31) - a;
  if (y < 0)
    a = 0u - a;
  return a;
}

static uint32_t turn_from_deg(double deg) {
  return (uint32_t)(int64_t)llround(deg / 360.0 * 4294967296.0);
}

static void ensure_lat_edges(int16_t r) {
  if (s_lat_edge_r == r)
    return;
  for (int k = 0; k <= YL_MASK_H; k++) {
    s_lat_edge[k] = (int32_t)lround(sin((90.0 - 180.0 * k / (double)YL_MASK_H) * YL_RAD) *
                                    (double)r * 256.0);
  }
  s_lat_edge_r = r;
}

static int lat_row(int32_t py) {
  int lo = 0;
  int hi = YL_MASK_H;
  while (lo < hi) {
    const int mid = (lo + hi + 1) >> 1;
    if (s_lat_edge[mid] >= py)
      lo = mid;
    else
      hi = mid - 1;
  }
  return lo < YL_MASK_H ? lo : YL_MASK_H - 1;
}

bool yl_globe_row_span(const YlGlobeGeom *g, int16_t y, int16_t *out_x_min, int16_t *out_x_max) {
  if (y < g->y0 || y >= g->y1)
    return false;
  int32_t hy = 2 * (g->cy - y) - 1;
  int32_t rem = 4 * (int32_t)g->r * (int32_t)g->r - hy * hy;
  if (rem < 0)
    return false;
  int32_t max_hx = (int32_t)isqrt32((uint32_t)rem);
  int16_t half_span = (int16_t)((max_hx + 1) >> 1);
  int16_t x_min = (int16_t)(g->cx - half_span);
  if (x_min < g->x0) x_min = g->x0;
  int16_t x_max = (int16_t)(g->cx + half_span);
  if (x_max > g->x1) x_max = g->x1;
  if (x_min >= x_max)
    return false;
  *out_x_min = x_min;
  *out_x_max = x_max;
  return true;
}

void yl_globe_geom_init(YlGlobeGeom *g, int16_t map_w, int16_t map_h, int16_t cx, int16_t cy, int16_t r) {
  g->map_w = map_w;
  g->map_h = map_h;
  g->cx = cx;
  g->cy = cy;
  g->r = r;
  int16_t x0 = (int16_t)(cx - r);
  if (x0 < 0) x0 = 0;
  int16_t x1 = (int16_t)(cx + r);
  if (x1 > map_w) x1 = map_w;
  int16_t y0 = (int16_t)(cy - r);
  if (y0 < 0) y0 = 0;
  int16_t y1 = (int16_t)(cy + r);
  if (y1 > map_h) y1 = map_h;
  g->x0 = x0;
  g->x1 = x1;
  g->y0 = y0;
  g->y1 = y1;
  g->sample_w = (int16_t)(x1 - x0);
  g->sample_h = (int16_t)(y1 - y0);
  g->land_bytes = (uint16_t)(((int32_t)g->sample_w * (int32_t)g->sample_h + 7) >> 3);

  uint32_t disc = 0;
  for (int16_t y = y0; y < y1; y++) {
    int16_t xs, xe;
    if (yl_globe_row_span(g, y, &xs, &xe))
      disc += (uint32_t)(xe - xs);
  }
  g->disc_samples = (uint16_t)disc;
  g->disc_bytes = (uint16_t)((disc + 7u) >> 3);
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

// Sub-lunar point: where the Moon is overhead. Main terms of the lunar series
// (Meeus, Astronomical Algorithms, ch. 47) stay within ~0.35 deg of astropy.
void yl_moon_at(int64_t unix_sec, double *out_lon, double *out_lat) {
  const double n = (double)unix_sec / 86400.0 - 10957.5;
  const double d = (297.8502 + 12.19074912 * n) * YL_RAD;   // mean elongation
  const double m = (357.5291 + 0.98560028 * n) * YL_RAD;    // Sun's mean anomaly
  const double mp = (134.9634 + 13.06499295 * n) * YL_RAD;  // Moon's mean anomaly
  const double f = (93.2721 + 13.22935024 * n) * YL_RAD;    // argument of latitude
  const double lambda = (218.3165 + 13.17639648 * n + 6.289 * sin(mp) + 1.274 * sin(2.0 * d - mp) +
                         0.658 * sin(2.0 * d) + 0.214 * sin(2.0 * mp) - 0.186 * sin(m) -
                         0.114 * sin(2.0 * f)) * YL_RAD;
  const double beta = (5.128 * sin(f) + 0.281 * sin(mp + f) + 0.278 * sin(mp - f) +
                       0.173 * sin(2.0 * d - f)) * YL_RAD;
  const double tilt = (23.439 - 0.0000004 * n) * YL_RAD;
  const double sin_b = sin(beta);
  const double cos_b = cos(beta);
  const double sin_t = sin(tilt);
  const double cos_t = cos(tilt);
  const double sin_l = sin(lambda);
  const double ra = atan2(sin_l * cos_t - (sin_b / cos_b) * sin_t, cos(lambda)) / YL_RAD;
  const double gmst = 280.46061837 + 360.98564736629 * n;
  double wrapped = fmod(fmod(ra - gmst, 360.0) + 540.0, 360.0);
  if (wrapped < 0.0)
    wrapped += 360.0;
  *out_lon = wrapped - 180.0;
  *out_lat = asin(sin_b * cos_t + cos_b * sin_t * sin_l) / YL_RAD;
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

// Inverse orthographic projection at 1 px per sample using integer fixed-point math
// (1/256 px positions, Q15 view rotation, binary turns) to avoid soft-float trig per pixel.
void yl_cache_land(const YlGlobeGeom *g, const uint8_t *world_mask,
                   double lon_deg, double lat_deg, uint8_t *land_bits) {
  memset(land_bits, 0, g->land_bytes);
  ensure_lat_edges(g->r);

  const int32_t r2 = 4 * (int32_t)g->r * (int32_t)g->r;
  const int32_t c0 = (int32_t)lround(cos(lat_deg * YL_RAD) * 32768.0);
  const int32_t s0 = (int32_t)lround(sin(lat_deg * YL_RAD) * 32768.0);
  // +180 deg: mask column 0 is longitude -180.
  const uint32_t lon0 = turn_from_deg(lon_deg) + 0x80000000u;

  for (int16_t y = g->y0; y < g->y1; y++) {
    int16_t x_min, x_max;
    if (!yl_globe_row_span(g, y, &x_min, &x_max))
      continue;
    const int32_t hy = 2 * (g->cy - y) - 1;
    const int32_t yq = hy * 128;
    const int32_t rem_y = r2 - hy * hy;
    const int32_t row = (int32_t)(y - g->y0) * g->sample_w;
    for (int16_t x = x_min; x < x_max; x++) {
      const int32_t hx = 2 * (x - g->cx) + 1;
      const int32_t zq = (int32_t)isqrt32((uint32_t)(rem_y - hx * hx) << 14);
      const int32_t py = (yq * c0 + zq * s0) >> 15;
      const int32_t pz = (zq * c0 - yq * s0) >> 15;
      const uint32_t a = lon0 + atan2_turn(hx * 128, pz);
      const int mx = (int)(((uint64_t)a * YL_MASK_W) >> 32);
      const int bit = lat_row(py) * YL_MASK_W + mx;
      if ((world_mask[bit >> 3] >> (bit & 7)) & 1) {
        const int32_t idx = row + (x - g->x0);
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
  double xn = (double)(2 * (x - g->cx) + 1) / (2.0 * (double)g->r);
  double d = row_base - sf->vx * xn;
  double z2 = c - xn * xn;
  if (z2 < 0.0) z2 = 0.0;
  if (sf->vz >= 0.0)
    return (d > 0.0 && sf->vz2 * z2 < d * d) ? 1 : 0;
  return (d > 0.0 || (d < 0.0 ? sf->vz2 * z2 > d * d : z2 > 0.0)) ? 1 : 0;
}

YlScanline yl_scanline_terminator(const YlGlobeGeom *g, const YlSunFrame *sf, int16_t y) {
  YlScanline out = { 0, 0, 0, 0, 0, false };
  int16_t x_min, x_max;
  if (!yl_globe_row_span(g, y, &x_min, &x_max))
    return out;

  double yn = (double)(2 * (g->cy - y) - 1) / (2.0 * (double)g->r);
  double c = 1.0 - yn * yn;
  if (c < 0.0) c = 0.0;
  double half = sqrt(c);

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
        int16_t rx = (int16_t)floor((double)g->cx - 0.5 + r * (double)g->r);
        int16_t p = rx - 2;
        if (p < prev) p = prev;
        int16_t hi = rx + 4;
        if (hi > x_max) hi = x_max;
        while (p < hi && is_sample_night(g, p, c, row_base, sf) == n_cur)
          p += 1;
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

uint32_t yl_fnv1a(uint32_t h, const uint8_t *data, size_t n) {
  for (size_t i = 0; i < n; i++)
    h = (h ^ data[i]) * 16777619u;
  return h;
}

uint32_t yl_world_mask_hash(const uint8_t *world_mask, size_t len) {
  return yl_fnv1a(2166136261u, world_mask, len) | 1u;
}

void yl_land_head_init(YlLandHead *head, const YlGlobeGeom *g, double lon, double lat,
                       uint32_t mask_hash, uint32_t checksum) {
  memset(head, 0, sizeof(*head));
  head->version = YL_LAND_CACHE_VERSION;
  head->bytes = g->disc_bytes;
  head->cx = g->cx;
  head->cy = g->cy;
  head->r = g->r;
  head->x0 = g->x0;
  head->y0 = g->y0;
  head->sample_w = g->sample_w;
  head->sample_h = g->sample_h;
  head->mask_hash = mask_hash;
  head->checksum = checksum;
  head->lon = lon == 0.0 ? 0.0 : lon;
  head->lat = lat == 0.0 ? 0.0 : lat;
}

bool yl_land_save_chunks(const YlGlobeGeom *g, const uint8_t *land_bits, double lon, double lat,
                         uint32_t mask_hash, uint32_t head_key, uint32_t data_key_base,
                         YlLandWriteFn write_fn, void *ctx) {
  uint8_t chunk[YL_LAND_CHUNK_BYTES];
  uint32_t hash = 2166136261u;
  uint32_t key = data_key_base;
  size_t n = 0;
  memset(chunk, 0, sizeof(chunk));

  for (int16_t y = g->y0; y < g->y1; y++) {
    int16_t x_min, x_max;
    if (!yl_globe_row_span(g, y, &x_min, &x_max))
      continue;
    int32_t row = (int32_t)(y - g->y0) * g->sample_w;
    for (int16_t x = x_min; x < x_max; x++) {
      int32_t idx = row + (x - g->x0);
      if ((land_bits[idx >> 3] >> (idx & 7)) & 1)
        chunk[n >> 3] |= (uint8_t)(1u << (n & 7));
      if (++n == YL_LAND_CHUNK_BYTES * 8) {
        hash = yl_fnv1a(hash, chunk, YL_LAND_CHUNK_BYTES);
        if (!write_fn(key++, chunk, YL_LAND_CHUNK_BYTES, ctx))
          return false;
        memset(chunk, 0, sizeof(chunk));
        n = 0;
      }
    }
  }
  if (n > 0) {
    size_t len = (n + 7) >> 3;
    hash = yl_fnv1a(hash, chunk, len);
    if (!write_fn(key++, chunk, len, ctx))
      return false;
  }

  // Write the header last so an interrupted save fails checksum on next launch.
  YlLandHead head;
  yl_land_head_init(&head, g, lon, lat, mask_hash, hash);
  return write_fn(head_key, &head, sizeof(head), ctx);
}

bool yl_land_load_chunks(const YlGlobeGeom *g, double lon, double lat, uint32_t mask_hash,
                         uint32_t head_key, uint32_t data_key_base,
                         YlLandReadFn read_fn, void *ctx, uint8_t *land_bits) {
  YlLandHead stored;
  if (!read_fn(head_key, &stored, sizeof(stored), ctx))
    return false;
  YlLandHead want;
  yl_land_head_init(&want, g, lon, lat, mask_hash, stored.checksum);
  if (memcmp(&want, &stored, sizeof(want)) != 0)
    return false;

  uint8_t chunk[YL_LAND_CHUNK_BYTES];
  uint32_t hash = 2166136261u;
  uint32_t key = data_key_base;
  size_t remaining = g->disc_bytes;
  size_t n = 0;
  memset(land_bits, 0, g->land_bytes);

  for (int16_t y = g->y0; y < g->y1; y++) {
    int16_t x_min, x_max;
    if (!yl_globe_row_span(g, y, &x_min, &x_max))
      continue;
    int32_t row = (int32_t)(y - g->y0) * g->sample_w;
    for (int16_t x = x_min; x < x_max; x++, n++) {
      if (n == YL_LAND_CHUNK_BYTES * 8)
        n = 0;
      if (n == 0) {
        size_t len = remaining < YL_LAND_CHUNK_BYTES ? remaining : YL_LAND_CHUNK_BYTES;
        if (len == 0 || !read_fn(key++, chunk, len, ctx))
          return false;
        remaining -= len;
        hash = yl_fnv1a(hash, chunk, len);
      }
      if ((chunk[n >> 3] >> (n & 7)) & 1) {
        int32_t idx = row + (x - g->x0);
        land_bits[idx >> 3] |= (uint8_t)(1u << (idx & 7));
      }
    }
  }
  return remaining == 0 && hash == stored.checksum;
}

int yl_battery_fill_width(int percent, int inner_w) {
  if (percent < 0) percent = 0;
  if (percent > 100) percent = 100;
  if (inner_w <= 0) return 0;
  int w = (percent * inner_w + 50) / 100;
  if (percent > 0 && w < 1)
    w = 1;
  if (w > inner_w)
    w = inner_w;
  return w;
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
  YlSolarDay out = { k, 0, 0 };
  double denom = cos(lat_r) * cos(dec_r);
  if (fabs(denom) < 1e-6)
    return out;
  double cos_h = (YL_NIGHT_SIN - sin(lat_r) * sin(dec_r)) / denom;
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
    uint8_t n_days = wx->solar_count > 4 ? 4 : wx->solar_count;
    phase = yl_solar_phase_in(wx->solar_days, n_days, now_sec);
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
  // Avoid 64-bit runtime division (__aeabi_uldivmod) on ARM Pebble targets.
  const uint64_t max_q = 922337203685477580ULL; // INT64_MAX / 10
  const uint64_t max_r = neg ? 8u : 7u;
  uint64_t val = 0;
  while (i < len) {
    if (s[i] < '0' || s[i] > '9')
      return false;
    uint64_t d = (uint64_t)(s[i] - '0');
    if (val > max_q || (val == max_q && d > max_r))
      return false;
    val = val * 10u + d;
    i++;
  }
  if (neg)
    *out = (val == (uint64_t)INT64_MAX + 1u) ? INT64_MIN : -(int64_t)val;
  else
    *out = (int64_t)val;
  return true;
}

typedef struct {
  const char *ptr;
  size_t len;
} CsvField;

static int split_csv_range(const char *csv, size_t len, CsvField *fields, int max_fields) {
  int count = 0;
  const char *p = csv;
  const char *end = csv + len;
  while (count < max_fields) {
    const char *comma = memchr(p, ',', (size_t)(end - p));
    if (comma) {
      fields[count].ptr = p;
      fields[count].len = (size_t)(comma - p);
      count++;
      p = comma + 1;
    } else {
      fields[count].ptr = p;
      fields[count].len = (size_t)(end - p);
      count++;
      break;
    }
  }
  return count;
}

static void parse_rain_trailer(const char *s, YlPersistWx *out) {
  if (!s || !s[0])
    return;
  CsvField tokens[YL_MAX_RAIN_SPANS];
  int count = split_csv_range(s, strlen(s), tokens, YL_MAX_RAIN_SPANS);
  for (int i = 0; i < count && out->rain_count < YL_MAX_RAIN_SPANS; i++) {
    const char *tok = tokens[i].ptr;
    size_t len = tokens[i].len;
    if (len < 3)
      continue;
    const char *dash = memchr(tok + 1, '-', len - 1);
    if (!dash)
      continue;
    size_t left_len = (size_t)(dash - tok);
    size_t right_len = len - left_len - 1;
    int64_t start = 0, end = 0;
    if (!parse_i64_slice(tok, left_len, &start) ||
        !parse_i64_slice(dash + 1, right_len, &end))
      continue;
    if (start > 0 && end > start) {
      // Insertion-sort by start time so downstream ruler merging is order-independent.
      uint8_t pos = out->rain_count;
      while (pos > 0 && out->rain_spans[pos - 1].start > start) {
        out->rain_spans[pos] = out->rain_spans[pos - 1];
        pos--;
      }
      out->rain_spans[pos].start = start;
      out->rain_spans[pos].end = end;
      out->rain_count++;
    }
  }
}

bool yl_persist_wx_valid(const YlPersistWx *wx) {
  if (!wx || wx->version != YL_PERSIST_VERSION || !wx->has_loc)
    return false;
  double lat = (double)wx->lat;
  double lon = (double)wx->lon;
  if (!isfinite(lat) || !isfinite(lon) || fabs(lat) > 90.0 || fabs(lon) > 180.0)
    return false;
  if (wx->solar_count > 4 || wx->rain_count > YL_MAX_RAIN_SPANS)
    return false;
  if (wx->utc_offset < -86400 || wx->utc_offset > 86400)
    return false;
  if (wx->has_weather && (wx->temp < -200 || wx->temp > 200 || !yl_valid_wmo_code(wx->code)))
    return false;
  return true;
}

YlParseResult yl_parse_payload(const char *csv, int64_t now_sec, YlPersistWx *out) {
  if (!csv || !csv[0])
    return YL_PARSE_ERROR;
  const char *semi = strchr(csv, ';');
  size_t main_len = semi ? (size_t)(semi - csv) : strlen(csv);
  CsvField fields[24];
  int n = split_csv_range(csv, main_len, fields, 24);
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
  if (temp_d < -200.0 || temp_d > 200.0 || code_d < 0.0 || code_d > 99.0)
    return YL_PARSE_LOC_ONLY;

  int code = (int)code_d;
  if ((double)code != code_d || !yl_valid_wmo_code(code))
    return YL_PARSE_LOC_ONLY;

  int32_t offset = 0;
  if (n >= 6) {
    int64_t off64 = 0;
    if (parse_i64_slice(fields[5].ptr, fields[5].len, &off64) &&
        off64 >= -86400 && off64 <= 86400)
      offset = (int32_t)off64;
  }

  int64_t today = floor_div_i64(now_sec + offset, 86400);
  uint8_t solar_count = 0;
  for (int i = 6; i < n && solar_count < 4; i += 3) {
    int64_t t_sec = 0;
    if (!parse_i64_slice(fields[i].ptr, fields[i].len, &t_sec))
      continue;
    // Open-Meteo daily.time is local midnight; round to nearest day so a +/-1 h
    // DST transition between yesterday and today never shifts a day index by 1.
    int64_t stamp = floor_div_i64(t_sec + offset + 43200, 86400);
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
  if (semi && semi[1])
    parse_rain_trailer(semi + 1, out);

  return YL_PARSE_FULL;
}

int yl_ruler_rain_spans(const YlPersistWx *wx, const YlSolarPhase *phase,
                        int16_t left, int16_t right, YlRulerSpan *out, int max_out) {
  if (!wx || !wx->has_weather || wx->rain_count == 0 ||
      !phase || !phase->valid || phase->end <= phase->start ||
      right <= left || !out || max_out <= 0)
    return 0;
  uint8_t n_rain = wx->rain_count > YL_MAX_RAIN_SPANS ? YL_MAX_RAIN_SPANS : wx->rain_count;
  double phase_dur = (double)(phase->end - phase->start);
  double span_px = (double)(right - left);
  int count = 0;
  for (uint8_t i = 0; i < n_rain; i++) {
    int64_t a = wx->rain_spans[i].start;
    int64_t b = wx->rain_spans[i].end;
    if (a < phase->start) a = phase->start;
    if (b > phase->end) b = phase->end;
    if (b <= a)
      continue;
    int16_t x0 = (int16_t)(left + (int16_t)llround((double)(a - phase->start) / phase_dur * span_px));
    int16_t x1 = (int16_t)(left + (int16_t)llround((double)(b - phase->start) / phase_dur * span_px));
    if (x0 < left) x0 = left;
    if (x0 > right) x0 = right;
    if (x1 < x0) x1 = x0;
    if (x1 > right) x1 = right;
    if (count > 0 && x0 <= out[count - 1].x1 + 1 && x1 >= out[count - 1].x0 - 1) {
      if (x0 < out[count - 1].x0)
        out[count - 1].x0 = x0;
      if (x1 > out[count - 1].x1)
        out[count - 1].x1 = x1;
    } else if (count < max_out) {
      out[count].x0 = x0;
      out[count].x1 = x1;
      count++;
    }
  }
  return count;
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
