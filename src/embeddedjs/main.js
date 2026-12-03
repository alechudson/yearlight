import Poco from "commodetto/Poco";
import Message from "pebble/message";
import { MASK, MASK_W, MASK_H } from "worldmask";
import { STAR_N, STAR_X, STAR_Y, STAR_SHAPE, litStarCount } from "yearstars";

const render = new Poco(screen);

// Round 2 (gabbro, 260x260) stacks the same sky-over-HUD layout inside the
// circle: a larger globe, and HUD rows pulled in from the curved edge.
const ROUND = render.width > 0 && render.width === render.height;
let LAYOUT = ROUND ? {
	mapW: 260, mapH: 150, globeCY: 78, globeR: 70,
	captionY: 192, captionInset: 36,
	rulerY: 216, solarLabelY: 221, rulerInset: 56, solarLabelInset: 56,
} : {
	mapW: 200, mapH: 132, globeCY: 66, globeR: 64,
	// The bottom row stays clear of the rounded screen corners the appstore's
	// Time 2 frame draws over screenshots.
	captionY: 174, captionInset: 9,
	rulerY: 200, solarLabelY: 205, rulerInset: 16, solarLabelInset: 16,
};
const MAP_W = LAYOUT.mapW;
const MAP_H = LAYOUT.mapH;
const GLOBE_CX = MAP_W / 2;
const GLOBE_CY = LAYOUT.globeCY;
const GLOBE_R = LAYOUT.globeR;
const CAPTION_Y = LAYOUT.captionY;
const CAPTION_INSET = LAYOUT.captionInset;
const RULER_Y = LAYOUT.rulerY;
const SOLAR_LABEL_Y = LAYOUT.solarLabelY;
const SOLAR_INSET = LAYOUT.rulerInset;
const SOLAR_LABEL_INSET = LAYOUT.solarLabelInset;
// Only startup reads the table; release it like the star and mask hex.
LAYOUT = null;

const timeFont = new render.Font("Bitham-Bold", 42);
const dateFont = new render.Font("Gothic-Bold", 18);
const smallFont = new render.Font("Gothic-Bold", 14);

const black = render.makeColor(0, 0, 0);
const white = render.makeColor(255, 255, 255);
const yellow = render.makeColor(255, 255, 0);
const cyan = render.makeColor(0, 255, 255);
const darkGray = render.makeColor(85, 85, 85);
const lightGray = render.makeColor(170, 170, 170);
const deepBlue = render.makeColor(0, 0, 170);
const dayOcean = render.makeColor(0, 0, 255);
const nightOcean = render.makeColor(0, 0, 85);
const dayLand = render.makeColor(0, 255, 0);
const nightLand = render.makeColor(0, 85, 0);

const THEMES = [
	{ sky: black, paper: white, ink: black, muted: darkGray, star: white, season: cyan },
	{ sky: black, paper: black, ink: white, muted: lightGray, star: white, season: cyan },
	{ sky: white, paper: white, ink: black, muted: darkGray, star: black, season: deepBlue },
	{ sky: darkGray, paper: darkGray, ink: white, muted: white, star: white, season: cyan },
	{ sky: black, paper: darkGray, ink: white, muted: white, star: white, season: cyan },
];
let theme = THEMES[0];

const DAYS = ["SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT"];
const MONTHS = ["JAN", "FEB", "MAR", "APR", "MAY", "JUN",
	"JUL", "AUG", "SEP", "OCT", "NOV", "DEC"];

const state = {
	status: "loading",
	weather: null,
	lat: null,
	lon: null,
};

let lastDate = new Date();
let phoneWritable = false;
let defaultGlobe = false;
const phone = new Message({
	// Array order is the message key number: package.json lists PAYLOAD, CMD, THEME.
	keys: ["PAYLOAD", "CMD", "THEME"],
	input: 512,
	output: 64,
	onReadable() {
		const msg = this.read();
		const payload = msg.get("PAYLOAD");
		const themeChanged = applyTheme(msg.get("THEME"), false, !!payload);
		if (payload) {
			if (!applyPayload(payload) && themeChanged)
				drawScreen();
		}
	},
	onWritable() {
		phoneWritable = true;
	},
	onSuspend() {
		phoneWritable = false;
	}
});

function sunAt(now) {
	// Low-precision solar coordinates (Astronomical Almanac): about 0.01° in
	// declination and a few seconds of equation of time, with no drift across years.
	const n = now.getTime() / 86400000 - 10957.5;
	const rad = Math.PI / 180;
	const mean = (280.460 + 0.9856474 * n) % 360;
	const g = (357.528 + 0.9856003 * n) * rad;
	const lambda = (mean + 1.915 * Math.sin(g) + 0.020 * Math.sin(2 * g)) * rad;
	const tilt = (23.439 - 0.0000004 * n) * rad;
	const ra = Math.atan2(Math.cos(tilt) * Math.sin(lambda), Math.cos(lambda)) / rad;
	const equation = 4 * (((mean - ra) % 360 + 540) % 360 - 180);
	const declination = Math.asin(Math.sin(tilt) * Math.sin(lambda));
	const minutes = now.getUTCHours() * 60 + now.getUTCMinutes() + now.getUTCSeconds() / 60;
	// Map x=0 is longitude -180; map y grows southward.
	const x = 2 * Math.PI - (minutes + equation) * Math.PI / 720;
	const y = -declination;
	return {
		sinX: Math.sin(x),
		cosX: Math.cos(x),
		sinY: Math.sin(y),
		cosY: Math.cos(y),
		lon: x * 180 / Math.PI - 180,
		lat: declination * 180 / Math.PI,
	};
}

// sin(-0.833°): NOAA apparent sunrise (refraction + solar radius). Same cost as < 0.
const NIGHT_SIN = Math.sin(-0.833 * Math.PI / 180);

const GLOBE_TILT_MAX = 40;

function isNightLonLat(lon, lat, sun) {
	const xA = (lon + 180) * Math.PI / 180;
	const latR = lat * Math.PI / 180;
	return sun.sinY * Math.sin(-latR) + sun.cosY * Math.cos(latR) * (sun.cosX * Math.cos(xA) + sun.sinX * Math.sin(xA)) < NIGHT_SIN;
}

function projectGlobe(lon, lat, lon0, sinLat0, cosLat0) {
	const latR = lat * Math.PI / 180;
	const dlon = lon * Math.PI / 180 - lon0;
	const sinLat = Math.sin(latR);
	const cosLat = Math.cos(latR);
	if (sinLat0 * sinLat + cosLat0 * cosLat * Math.cos(dlon) < 0)
		return null;
	return {
		x: (GLOBE_CX + GLOBE_R * cosLat * Math.sin(dlon)) | 0,
		y: (GLOBE_CY - GLOBE_R * (cosLat0 * sinLat - sinLat0 * cosLat * Math.cos(dlon))) | 0,
	};
}

function pad2(n) {
	return String(n).padStart(2, "0");
}

function formatTime(now) {
	if (watch.hour12) {
		let hours = now.getHours() % 12;
		if (hours === 0)
			hours = 12;
		return String(hours) + ":" + pad2(now.getMinutes());
	}
	return pad2(now.getHours()) + ":" + pad2(now.getMinutes());
}

function moodFor(code) {
	// Open-Meteo WMO weather interpretation codes.
	switch (code) {
		case 0: return "CLEAR";
		case 1: case 2: case 3: return "CLOUD";
		case 45: case 48: return "FOG";
		case 51: case 53: case 55: case 56: case 57: return "DRIZL";
		case 61: case 63: case 65: case 66: case 67: return "RAIN";
		case 71: case 73: case 75: case 77: case 85: case 86: return "SNOW";
		case 80: case 81: case 82: return "SHWR";
		case 95: case 96: case 99: return "STORM";
	}
}

function isLand(lon, lat) {
	let x = ((lon + 180) / 360 * MASK_W) | 0;
	let y = ((90 - lat) / 180 * MASK_H) | 0;
	x = ((x % MASK_W) + MASK_W) % MASK_W;
	if (y < 0)
		y = 0;
	else if (y >= MASK_H)
		y = MASK_H - 1;
	const i = y * MASK_W + x;
	return (MASK[i >> 3] >> (i & 7)) & 1;
}

function viewOrigin() {
	if (state.lat !== null) {
		let lat = state.lat;
		if (lat > GLOBE_TILT_MAX)
			lat = GLOBE_TILT_MAX;
		else if (lat < -GLOBE_TILT_MAX)
			lat = -GLOBE_TILT_MAX;
		return { lon: state.lon, lat };
	}
	return { lon: -90, lat: 15 };
}

const TERMINATOR_MS = 30 * 60 * 1000;
const globeDrawn = { lon: 9999, lat: 9999, step: -1, stars: -1 };
const GLOBE_COLORS = [dayOcean, nightOcean, dayLand, nightLand];

// Globe samples sit on even pixels and read the pixel center at +1; these bound
// the ones inside the disc, so the sky around the globe costs no work.
const GLOBE_X0 = Math.max(0, (GLOBE_CX - GLOBE_R) & ~1);
const GLOBE_X1 = Math.min(MAP_W - 2, (GLOBE_CX + GLOBE_R - 1) & ~1) + 2;
const GLOBE_Y0 = Math.max(0, (GLOBE_CY - GLOBE_R) & ~1);
const GLOBE_Y1 = Math.min(MAP_H - 2, (GLOBE_CY + GLOBE_R - 1) & ~1) + 2;

// One land bit per 2x2 globe sample. Land depends only on the view origin, so the
// asin/atan2 inverse projection runs on relocation, not on every terminator step.
const SAMPLE_W = (GLOBE_X1 - GLOBE_X0) >> 1;
const landBits = new Uint8Array((SAMPLE_W * ((GLOBE_Y1 - GLOBE_Y0) >> 1) + 7) >> 3);
const landFor = { lon: 9999, lat: 9999 };

function cacheLand(origin, lon0, sinLat0, cosLat0) {
	landBits.fill(0);
	for (let y = GLOBE_Y0; y < GLOBE_Y1; y += 2) {
		const yn = (GLOBE_CY - (y + 1)) / GLOBE_R;
		const yy = yn * yn;
		if (yy > 1)
			continue;
		const maxDx = Math.sqrt(1 - yy) * GLOBE_R;
		const xStart = Math.max(GLOBE_X0, Math.floor(GLOBE_CX - 1 - maxDx) & ~1);
		const xEnd = Math.min(GLOBE_X1, (Math.ceil(GLOBE_CX - 1 + maxDx) + 2) & ~1);
		const row = ((y - GLOBE_Y0) >> 1) * SAMPLE_W;
		for (let x = xStart; x < xEnd; x += 2) {
			const xn = (x + 1 - GLOBE_CX) / GLOBE_R;
			const rr = xn * xn + yy;
			if (rr > 1)
				continue;
			const z = Math.sqrt(1 - rr);
			const lat = Math.asin(Math.max(-1, Math.min(1, yn * cosLat0 + z * sinLat0))) * 180 / Math.PI;
			let lon = (lon0 + Math.atan2(xn, z * cosLat0 - yn * sinLat0)) * 180 / Math.PI;
			lon = ((lon + 180) % 360 + 360) % 360 - 180;
			if (isLand(lon, lat)) {
				const i = row + ((x - GLOBE_X0) >> 1);
				landBits[i >> 3] |= 1 << (i & 7);
			}
		}
	}
	landFor.lon = origin.lon;
	landFor.lat = origin.lat;
}

function isSampleNight(x, c, rowBase, vx, vz, vz2) {
	const xn = (x + 1 - GLOBE_CX) / GLOBE_R;
	const d = rowBase - vx * xn;
	const z2 = c - xn * xn;
	return vz >= 0
		? (d > 0 && vz2 * z2 < d * d ? 1 : 0)
		: (d > 0 || (d < 0 ? vz2 * z2 > d * d : z2 > 0) ? 1 : 0);
}

function drawGlobeSpan(y, row, xFrom, xTo, night) {
	let runX = xFrom;
	let runLand = -1;
	for (let x = xFrom; x < xTo; x += 2) {
		const i = row + ((x - GLOBE_X0) >> 1);
		const land = (landBits[i >> 3] >> (i & 7)) & 1;
		if (land === runLand)
			continue;
		if (runLand >= 0)
			render.fillRectangle(GLOBE_COLORS[night + (runLand << 1)], runX, y, x - runX, 2);
		runX = x;
		runLand = land;
	}
	if (runLand >= 0)
		render.fillRectangle(GLOBE_COLORS[night + (runLand << 1)], runX, y, xTo - runX, 2);
}

function drawMap(sun, origin) {
	const lon0 = origin.lon * Math.PI / 180;
	const lat0 = origin.lat * Math.PI / 180;
	const sinLat0 = Math.sin(lat0);
	const cosLat0 = Math.cos(lat0);
	const sinLon0 = Math.sin(lon0);
	const cosLon0 = Math.cos(lon0);
	if (landFor.lon !== origin.lon || landFor.lat !== origin.lat)
		cacheLand(origin, lon0, sinLat0, cosLat0);
	// isNightLonLat as a dot product in the globe's view frame. On each scanline
	// the terminator is a quadratic in xn (at most 2 roots), so the inner loop
	// runs pure integer land-bit runs with zero per-pixel floating-point math.
	const sunX = -sun.cosY * sun.cosX;
	const sunY = -sun.cosY * sun.sinX;
	const sunZ = -sun.sinY;
	const a = sunX * cosLon0 + sunY * sinLon0;
	const vx = sunY * cosLon0 - sunX * sinLon0;
	const vy = sunZ * cosLat0 - a * sinLat0;
	const vz = a * cosLat0 + sunZ * sinLat0;
	const vz2 = vz * vz;
	const A = vx * vx + vz2;
	render.fillRectangle(theme.sky, 0, 0, MAP_W, MAP_H);
	for (let y = GLOBE_Y0; y < GLOBE_Y1; y += 2) {
		const yn = (GLOBE_CY - (y + 1)) / GLOBE_R;
		const c = 1 - yn * yn;
		if (c < 0)
			continue;
		const half = Math.sqrt(c);
		const maxDx = half * GLOBE_R;
		let xMin = Math.max(GLOBE_X0, Math.floor(GLOBE_CX - 1 - maxDx) & ~1);
		while (xMin < GLOBE_X1) {
			const xn = (xMin + 1 - GLOBE_CX) / GLOBE_R;
			if (xn * xn <= c)
				break;
			xMin += 2;
		}
		let xMax = Math.min(GLOBE_X1, (Math.ceil(GLOBE_CX - 1 + maxDx) + 2) & ~1);
		while (xMax > xMin) {
			const xn = (xMax - 1 - GLOBE_CX) / GLOBE_R;
			if (xn * xn <= c)
				break;
			xMax -= 2;
		}
		if (xMin >= xMax)
			continue;
		const rowBase = NIGHT_SIN - vy * yn;
		const row = ((y - GLOBE_Y0) >> 1) * SAMPLE_W;
		const n0 = isSampleNight(xMin, c, rowBase, vx, vz, vz2);
		let c0 = xMax;
		let c1 = xMax;
		if (A > 0) {
			const D = A * c - rowBase * rowBase;
			if (D >= 0) {
				const B = rowBase * vx;
				const s = Math.abs(vz) * Math.sqrt(D);
				let nCur = n0;
				let prev = xMin;
				for (let k = 0; k < (s > 0 ? 2 : 1); k++) {
					const r = (k === 0 ? B - s : B + s) / A;
					if (r < -half || r > half)
						continue;
					const rhs = rowBase - vx * r;
					if (vz !== 0 && (vz > 0 ? rhs < -1e-12 : rhs > 1e-12))
						continue;
					const rx = Math.floor(GLOBE_CX - 1 + r * GLOBE_R) & ~1;
					let p = Math.max(prev, rx - 2);
					const hi = Math.min(xMax, rx + 6);
					while (p < hi && isSampleNight(p, c, rowBase, vx, vz, vz2) === nCur)
						p += 2;
					if (p < hi && p > prev) {
						if (c0 === xMax)
							c0 = p;
						else
							c1 = p;
						nCur = 1 - nCur;
						prev = p;
					}
				}
			}
		}
		drawGlobeSpan(y, row, xMin, c0, n0);
		if (c0 < xMax)
			drawGlobeSpan(y, row, c0, c1, 1 - n0);
		if (c1 < xMax)
			drawGlobeSpan(y, row, c1, xMax, n0);
	}
}

// Bearings from the rectangular catalog clump in the round side lobes and on
// the rim. Sit the stars on a jittered hex lattice inside the visible circle,
// then shuffle with a fixed seed so the year fills evenly and nothing jumps.
if (ROUND) {
	const screen = MAP_W >> 1;
	const sky2 = (screen - 2) * (screen - 2);
	const clear2 = (GLOBE_R + 4) * (GLOBE_R + 4);
	function open(x, y) {
		if (x < 1 || x > 255 || y < 1 || y + 1 >= MAP_H)
			return false;
		for (let k = 0; k < 4; k++) {
			const px = x + (k & 1 ? 1 : -1);
			const py = y + (k & 2 ? 1 : -1);
			const dx = px + 0.5 - screen;
			const dy = py + 0.5 - screen;
			if (dx * dx + dy * dy > sky2)
				return false;
		}
		const gx = x + 0.5 - GLOBE_CX;
		const gy = y + 0.5 - GLOBE_CY;
		return gx * gx + gy * gy > clear2;
	}
	function mix(n) {
		n = (n ^ (n << 13)) >>> 0;
		n = (n ^ (n >>> 17)) >>> 0;
		n = (n ^ (n << 5)) >>> 0;
		return n >>> 0;
	}
	function count(step) {
		const rowH = step * Math.sqrt(3) / 2;
		let n = 0;
		for (let row = 0, y = rowH * 0.5; y < MAP_H - 1; row++, y += rowH) {
			const y0 = y | 0;
			for (let x = (row & 1) ? step * 0.5 : 1; x < 256; x += step)
				if (open(x | 0, y0))
					n++;
		}
		return n;
	}
	let step = 6.5;
	let cells = count(step);
	while (cells < STAR_N && step > 4) {
		step -= 0.25;
		cells = count(step);
	}
	const rowH = step * Math.sqrt(3) / 2;
	const gap2 = 16;
	let seen = 0;
	let placed = 0;
	let next = 0;
	for (let row = 0, y = rowH * 0.5; y < MAP_H - 1; row++, y += rowH) {
		const y0 = y | 0;
		for (let x = (row & 1) ? step * 0.5 : 1; x < 256; x += step) {
			const x0 = x | 0;
			if (!open(x0, y0))
				continue;
			if (seen === next && placed < STAR_N) {
				const h = mix(x0 + y0 * 257);
				let px = x0;
				let py = y0;
				if (h & 4)
					px += (h & 1) ? 1 : -1;
				else
					py += (h & 2) ? 1 : -1;
				if (!open(px, py)) {
					px = x0;
					py = y0;
				} else {
					for (let j = Math.max(0, placed - 48); j < placed; j++) {
						const dx = px - STAR_X[j];
						const dy = py - STAR_Y[j];
						if (dx * dx + dy * dy < gap2) {
							px = x0;
							py = y0;
							break;
						}
					}
				}
				STAR_X[placed] = px;
				STAR_Y[placed] = py;
				placed++;
				next = (placed * cells / STAR_N) | 0;
			}
			seen++;
		}
	}
	let seed = 0x9e3779b9;
	for (let i = STAR_N - 1; i > 0; i--) {
		seed = (seed * 1664525 + 1013904223) >>> 0;
		const j = seed % (i + 1);
		const tx = STAR_X[i];
		STAR_X[i] = STAR_X[j];
		STAR_X[j] = tx;
		const ty = STAR_Y[i];
		STAR_Y[i] = STAR_Y[j];
		STAR_Y[j] = ty;
	}
}

function drawStar(i, color) {
	const x = STAR_X[i];
	const y = STAR_Y[i];
	const shape = STAR_SHAPE[i];
	if (shape === 0)
		render.fillRectangle(color, x, y, 1, 1);
	else if (shape === 1)
		render.fillRectangle(color, x, y, 2, 1);
	else if (shape === 2) {
		render.fillRectangle(color, x - 1, y, 3, 1);
		render.fillRectangle(color, x, y - 1, 1, 3);
	} else
		render.fillRectangle(color, x - 1, y - 1, 3, 3);
}

function drawYearStars(now, n = litStarCount(now)) {
	const year = now.getFullYear();
	const leap = (year % 4 === 0 && year % 100 !== 0) || year % 400 === 0 ? 1 : 0;
	const s0 = 78 + leap;
	const s1 = 171 + leap;
	const s2 = 264 + leap;
	const s3 = 354 + leap;
	for (let i = 0; i < n; i++) {
		const season = i === s0 || i === s1 || i === s2 || i === s3;
		drawStar(i, season ? theme.season : theme.star);
	}
	if (s0 >= n) drawStar(s0, theme.season);
	if (s1 >= n) drawStar(s1, theme.season);
	if (s2 >= n) drawStar(s2, theme.season);
	if (s3 >= n) drawStar(s3, theme.season);
}

// 16px monochrome pictograms decoded from hex into one Uint16Array (zero JS array slots).
function hexVal(s, i) {
	const c = s.charCodeAt(i);
	return c < 58 ? c - 48 : c - 87;
}
const WEATHER_ICONS = new Uint16Array(112);
{
	const hex =
		"018001802004100803c007e00ff0cff3cff30ff007e003c01008200401800180" +
		"03c007800f001e001e003c003c003c003e003e001f021f860ffe07fc03f800e0" +
		"0000000003c007e00ff01ff87ffcfffefffefffe7ffc00000000000000000000" +
		"000003c007e00ff03ffc7ffe3ffc000000007ff87ff800001ffe1ffe00000000" +
		"000003c007e00ff03ffc7ffe7ffe3ffc00000000111022204440000011102220" +
		"0000000001802184318c19980db007e07ffe07e00db01998318c218401800000" +
		"000003c007e00ff03ffc7ffe7ffe3ffc030006000c001f80030006000c000800";
	for (let i = 0; i < 112; i++) {
		const o = i << 2;
		WEATHER_ICONS[i] = (hexVal(hex, o) << 12) | (hexVal(hex, o + 1) << 8)
			| (hexVal(hex, o + 2) << 4) | hexVal(hex, o + 3);
	}
}

function iconMood(now, phase) {
	if (!state.weather)
		return null;
	let mood = moodFor(state.weather.code);
	if (mood === "DRIZL" || mood === "SHWR")
		mood = "RAIN";
	if (mood === "CLEAR" && (phase ? phase.night : isNightLonLat(state.lon, state.lat, sunAt(now))))
		mood = "MOON";
	return mood;
}

// One rectangle per horizontal run of set bits; `scale` is the pixel size.
function drawBitRows(rows, offset, count, width, x, y, scale, color) {
	const top = 1 << (width - 1);
	for (let row = 0; row < count; row++) {
		const bits = rows[offset + row];
		if (!bits)
			continue;
		let col = 0;
		while (col < width) {
			if (!(bits & (top >> col))) {
				col++;
				continue;
			}
			const start = col;
			while (col < width && (bits & (top >> col)))
				col++;
			render.fillRectangle(color, x + start * scale, y + row * scale, (col - start) * scale, scale);
		}
	}
}

function drawWeatherIcon(mood, x, y, color) {
	let off = -1;
	switch (mood) {
		case "CLEAR": off = 0; break;
		case "MOON": off = 16; break;
		case "CLOUD": off = 32; break;
		case "FOG": off = 48; break;
		case "RAIN": off = 64; break;
		case "SNOW": off = 80; break;
		case "STORM": off = 96; break;
	}
	if (off >= 0)
		drawBitRows(WEATHER_ICONS, off, 16, 16, x, y, 1, color);
}

// A null offset means the watch's own time zone.
function formatSolarTime(date, offset) {
	if (!date)
		return "--:--";
	const utc = offset !== null;
	const local = utc ? new Date(date.getTime() + offset * 1000) : date;
	const hours = utc ? local.getUTCHours() : local.getHours();
	const minutes = utc ? local.getUTCMinutes() : local.getMinutes();
	if (watch.hour12)
		return (hours % 12 || 12) + ":" + pad2(minutes) + (hours < 12 ? "a" : "p");
	return pad2(hours) + ":" + pad2(minutes);
}

// Sunrise and sunset from sunAt when the forecast has none for now: the phone
// away for days, or the forecast service gone. Solar noon is when the subsolar
// longitude reaches the place; one correction step lands within a minute.
function computedSolarDay(k, lat, lon) {
	let t = (k + 0.5 - lon / 360) * 86400000;
	let sun = sunAt(new Date(t));
	t += ((sun.lon - lon + 540) % 360 - 180) * 240000;
	sun = sunAt(new Date(t));
	const latR = lat * Math.PI / 180;
	const decR = sun.lat * Math.PI / 180;
	const cosH = (NIGHT_SIN - Math.sin(latR) * Math.sin(decR)) / (Math.cos(latR) * Math.cos(decR));
	// Polar day or night: no sunrise or sunset to draw.
	if (!(cosH >= -1 && cosH <= 1))
		return { day: k, sunrise: null, sunset: null };
	const half = Math.acos(cosH) / Math.PI * 43200000;
	return { day: k, sunrise: new Date(t - half), sunset: new Date(t + half) };
}

const computedSolar = { k: NaN, lat: NaN, lon: NaN, days: null };

function computedSolarDays(now, lat, lon) {
	const k = Math.floor(now.getTime() / 86400000 + lon / 360);
	if (computedSolar.k !== k || computedSolar.lat !== lat || computedSolar.lon !== lon) {
		computedSolar.days = [computedSolarDay(k - 1, lat, lon), computedSolarDay(k, lat, lon), computedSolarDay(k + 1, lat, lon)];
		computedSolar.k = k;
		computedSolar.lat = lat;
		computedSolar.lon = lon;
	}
	return computedSolar.days;
}

let cachedPhaseWx = null;
let cachedPhaseLat = NaN;
let cachedPhaseLon = NaN;
let cachedPhase = null;

function solarPhaseFor(now) {
	const weather = state.weather;
	if (cachedPhaseWx === weather && cachedPhaseLat === state.lat && cachedPhaseLon === state.lon
		&& cachedPhase && cachedPhase.start <= now && now < cachedPhase.end)
		return cachedPhase;
	let phase = weather && solarPhaseIn(weather.solarDays, now);
	if (!phase && state.lat !== null) {
		phase = solarPhaseIn(computedSolarDays(now, state.lat, state.lon), now);
		// Forecast offsets are for the forecast place; otherwise show watch time.
		if (phase)
			phase.offset = weather ? weather.utcOffset : null;
	}
	cachedPhaseWx = weather;
	cachedPhaseLat = state.lat;
	cachedPhaseLon = state.lon;
	cachedPhase = phase || null;
	return cachedPhase;
}

function solarPhaseIn(days, now) {
	for (let i = 0; i < days.length; i++) {
		const day = days[i];
		if (day.sunrise && day.sunset && day.sunrise <= now && now < day.sunset)
			return { night: false, start: day.sunrise, end: day.sunset };
		const next = days[i + 1];
		if (next && next.day === day.day + 1 && day.sunset && next.sunrise
			&& day.sunset <= now && now < next.sunrise)
			return { night: true, start: day.sunset, end: next.sunrise };
	}
	return null;
}

const MOON_DATA = new Uint8Array(56);
{
	const hex =
		"1c22414141221c040e0f0f0f0e040c1e1f1f1f1e0c1c3e3f3f3f3e1c" +
		"1c3e7f7f7f3e1c1c3e7e7e7e3e1c183c7c7c7c3c1810387878783810";
	for (let i = 0; i < 56; i++)
		MOON_DATA[i] = (hexVal(hex, i << 1) << 4) | hexVal(hex, (i << 1) + 1);
}
const MOON_PHASES = [
	MOON_DATA.subarray(0, 7), MOON_DATA.subarray(7, 14),
	MOON_DATA.subarray(14, 21), MOON_DATA.subarray(21, 28),
	MOON_DATA.subarray(28, 35), MOON_DATA.subarray(35, 42),
	MOON_DATA.subarray(42, 49), MOON_DATA.subarray(49, 56),
];

function moonPhaseIndex(now) {
	// Meeus, Astronomical Algorithms: new moon JDE 2451550.1, synodic month.
	const jd = now.getTime() / 86400000 + 2440587.5;
	let phase = (jd - 2451550.1) / 29.530588853;
	phase -= Math.floor(phase);
	return Math.round(phase * 8) % 8;
}

function drawMoonPhase(index, x, y, color) {
	drawBitRows(MOON_DATA, index * 7, 7, 7, x, y, 2, color);
}

function drawSolarDot(x, y) {
	render.fillRectangle(theme.paper, x - 5, y - 5, 11, 11);
	render.fillRectangle(theme.ink, x - 3, y - 4, 7, 9);
	render.fillRectangle(theme.ink, x - 4, y - 3, 9, 7);
}

// Endpoint labels only change at sunrise/sunset, relocation, or 12/24h switch.
let rNight = null, rStartMs = NaN, rEndMs = NaN, rOffset, rHour12 = null, rStartText = "", rEndText = "";

function solarRuler(now, w, phase) {
	const weather = state.weather;
	const night = !!(phase && phase.night);
	const left = SOLAR_INSET;
	const right = w - SOLAR_INSET - 1;
	const offset = phase && phase.offset !== undefined ? phase.offset : weather ? weather.utcOffset : 0;
	const startMs = phase && phase.start ? phase.start.getTime() : NaN;
	const endMs = phase && phase.end ? phase.end.getTime() : NaN;
	const hour12 = !!watch.hour12;
	if (rNight !== night || rOffset !== offset || rHour12 !== hour12
		|| (rStartMs !== startMs && !(Number.isNaN(rStartMs) && Number.isNaN(startMs)))
		|| (rEndMs !== endMs && !(Number.isNaN(rEndMs) && Number.isNaN(endMs)))) {
		rNight = night;
		rStartMs = startMs;
		rEndMs = endMs;
		rOffset = offset;
		rHour12 = hour12;
		rStartText = (night ? "SET " : "RISE ") + formatSolarTime(phase && phase.start, offset);
		rEndText = (night ? "RISE " : "SET ") + formatSolarTime(phase && phase.end, offset);
	}
	return {
		left,
		right,
		night,
		x: phase ? left + Math.round((now - phase.start) / (phase.end - phase.start) * (right - left)) : null,
		startText: rStartText,
		endText: rEndText,
	};
}

// Bold Gothic digits touch at the HUD sizes, so "24" reads as one glyph;
// adjacent digits get a pixel of air.
const DIGIT_GAP = 1;

function isDigit(c) {
	return c >= "0" && c <= "9";
}

function trackedWidth(text, font) {
	let width = render.getTextWidth(text, font);
	for (let i = 1; i < text.length; i++) {
		if (isDigit(text[i - 1]) && isDigit(text[i]))
			width += DIGIT_GAP;
	}
	return width;
}

function drawTracked(text, font, color, x, y) {
	let start = 0;
	for (let i = 1; i <= text.length; i++) {
		if (i < text.length && !(isDigit(text[i - 1]) && isDigit(text[i])))
			continue;
		const part = text.slice(start, i);
		render.drawText(part, font, color, x, y);
		x += render.getTextWidth(part, font) + DIGIT_GAP;
		start = i;
	}
}

function drawRulerBar(ruler) {
	const { left, right, x } = ruler;
	const y = RULER_Y;
	render.fillRectangle(theme.ink, left, y, right - left + 1, 1);
	render.fillRectangle(theme.ink, left, y - 3, 1, 7);
	render.fillRectangle(theme.ink, right, y - 3, 1, 7);
	if (x !== null)
		drawSolarDot(x, y);
}

function drawSolarProgress(ruler, w) {
	drawRulerBar(ruler);
	drawTracked(ruler.startText, smallFont, theme.ink, SOLAR_LABEL_INSET, SOLAR_LABEL_Y);
	drawTracked(ruler.endText, smallFont, theme.ink,
		w - SOLAR_LABEL_INSET - trackedWidth(ruler.endText, smallFont), SOLAR_LABEL_Y);
}

function drawSunMark(x, y) {
	render.fillRectangle(black, x - 4, y - 1, 9, 3);
	render.fillRectangle(black, x - 1, y - 4, 3, 9);
	render.fillRectangle(yellow, x - 3, y, 7, 1);
	render.fillRectangle(yellow, x, y - 3, 1, 7);
	render.fillRectangle(yellow, x - 1, y - 1, 3, 3);
	render.fillRectangle(yellow, x - 3, y - 3, 1, 1);
	render.fillRectangle(yellow, x + 3, y - 3, 1, 1);
	render.fillRectangle(yellow, x - 3, y + 3, 1, 1);
	render.fillRectangle(yellow, x + 3, y + 3, 1, 1);
	render.fillRectangle(yellow, x - 2, y - 2, 1, 1);
	render.fillRectangle(yellow, x + 2, y - 2, 1, 1);
	render.fillRectangle(yellow, x - 2, y + 2, 1, 1);
	render.fillRectangle(yellow, x + 2, y + 2, 1, 1);
}

function drawLocationPin(x, y) {
	render.fillRectangle(black, x - 2, y - 1, 5, 3);
	render.fillRectangle(black, x - 1, y - 2, 3, 5);
	render.fillRectangle(white, x - 1, y - 1, 3, 3);
}

// Bottom of the clock strip: the caption row starts below it.
const CLOCK_H = CAPTION_Y - MAP_H;
let dDayKey = -1, dDateText = "", dStars = 0, dMoonStep = -1, dMoon = 0;
let hValid = false, hW = 0, hH = 0, hDayKey = -1, hTemp = NaN, hStale = false;
let hInk = -1, hMood = null, hMoon = -1, hRulerX, hStartText = "", hEndText = "";
// What the HUD below the clock last showed; minutes that only move the clock
// push the clock strip instead of the whole HUD, and ruler-dot moves push only
// the clock strip plus the 9px ruler band.
const hudDrawn = { ruler: null };

function invalidateHud() {
	hValid = false;
}

function drawScreen(event) {
	const now = event?.date ?? lastDate;
	if (event?.date)
		lastDate = event.date;

	const w = render.unobstructed.width;
	const h = render.unobstructed.height;
	// A timeline quick view on the round screen covers where the clock sits; lift
	// the HUD over the bottom of the globe so the clock stays visible above it.
	const hudY = Math.min(MAP_H, h - CLOCK_H);
	// The caption and ruler keep their rows under a quick view, so clear down to
	// the screen's bottom, not the obstruction's top, or each redraw stacks on the last.
	const hudH = render.height - hudY;
	const origin = viewOrigin();
	const step = (now.getTime() / TERMINATOR_MS) | 0;
	const dayKey = now.getFullYear() * 512 + now.getMonth() * 32 + now.getDate();
	if (dayKey !== dDayKey) {
		dDayKey = dayKey;
		dDateText = DAYS[now.getDay()] + " " + MONTHS[now.getMonth()] + " " + now.getDate();
		dStars = litStarCount(now);
	}
	const dateStr = dDateText;
	const stars = dStars;
	const canShade = state.lat !== null || defaultGlobe;
	const globeDirty = canShade && (globeDrawn.lon !== origin.lon || globeDrawn.lat !== origin.lat
		|| globeDrawn.step !== step || globeDrawn.stars !== stars);

	const phase = solarPhaseFor(now);
	const ruler = solarRuler(now, w, phase);
	const mood = iconMood(now, phase);
	if (step !== dMoonStep) {
		dMoonStep = step;
		dMoon = moonPhaseIndex(now);
	}
	const moon = dMoon;
	const stale = state.status === "stale";
	const temp = state.weather ? state.weather.temp : NaN;
	const ink = stale || !state.weather ? theme.muted : theme.ink;
	const hudBodyDirty = !hValid
		|| hW !== w || hH !== h || hDayKey !== dayKey
		|| hInk !== ink || hMood !== mood || hMoon !== moon
		|| hStale !== stale
		|| (hTemp !== temp && !(Number.isNaN(hTemp) && Number.isNaN(temp)))
		|| hStartText !== ruler.startText || hEndText !== ruler.endText;
	const dotMoved = hRulerX !== ruler.x;
	let full = true;
	let rulerOnly = false;

	if (!canShade) {
		render.begin();
		render.fillRectangle(theme.sky, 0, 0, MAP_W, MAP_H);
	} else if (globeDirty) {
		render.begin();
		const sun = sunAt(now);
		drawMap(sun, origin);
		drawYearStars(now, stars);
		const lat0 = origin.lat * Math.PI / 180;
		const sinLat0 = Math.sin(lat0);
		const cosLat0 = Math.cos(lat0);
		const lon0 = origin.lon * Math.PI / 180;
		const sunPip = projectGlobe(sun.lon, sun.lat, lon0, sinLat0, cosLat0);
		if (sunPip)
			drawSunMark(sunPip.x, sunPip.y);
		if (state.lat !== null) {
			const pin = projectGlobe(state.lon, state.lat, lon0, sinLat0, cosLat0);
			if (pin)
				drawLocationPin(pin.x, pin.y);
		}
		globeDrawn.lon = origin.lon;
		globeDrawn.lat = origin.lat;
		globeDrawn.step = step;
		globeDrawn.stars = stars;
	} else if (hudBodyDirty || (dotMoved && h < render.height))
		render.begin(0, hudY, w, hudH);
	else {
		render.begin(0, hudY, w, CLOCK_H);
		full = false;
		rulerOnly = dotMoved;
	}

	render.fillRectangle(theme.paper, 0, hudY, w, full ? hudH : CLOCK_H);

	const timeStr = formatTime(now);
	const period = watch.hour12 ? (now.getHours() < 12 ? "AM" : "PM") : "";
	const timeW = render.getTextWidth(timeStr, timeFont);
	const timeX = ((w - timeW) / 2) | 0;
	render.drawText(timeStr, timeFont, theme.ink, timeX, hudY);
	if (period)
		render.drawText(period, smallFont, theme.muted, timeX + timeW + 5, hudY + 26);

	if (full) {
		const weatherStr = state.weather ? String(temp) + "°" + (stale ? "!" : "") : "--°";
		drawTracked(dateStr, dateFont, theme.ink, CAPTION_INSET, CAPTION_Y);
		drawMoonPhase(moon, CAPTION_INSET + trackedWidth(dateStr, dateFont) + 8, CAPTION_Y + 3, theme.ink);
		const weatherX = w - CAPTION_INSET - trackedWidth(weatherStr, dateFont);
		drawTracked(weatherStr, dateFont, ink, weatherX, CAPTION_Y);
		drawWeatherIcon(mood, weatherX - 22, CAPTION_Y + 3, ink);
		drawSolarProgress(ruler, w);
		hValid = true;
		hW = w;
		hH = h;
		hDayKey = dayKey;
		hTemp = temp;
		hStale = stale;
		hInk = ink;
		hMood = mood;
		hMoon = moon;
		hRulerX = ruler.x;
		hStartText = ruler.startText;
		hEndText = ruler.endText;
		hudDrawn.ruler = ruler.x + " " + ruler.startText + " " + ruler.endText;
	}

	render.end();

	if (rulerOnly) {
		// All ruler ink (line, 7px end ticks, 9px dot) lives within RULER_Y +/- 4,
		// leaving the caption above and solar labels below untouched.
		render.begin(0, RULER_Y - 4, w, 9);
		render.fillRectangle(theme.paper, 0, RULER_Y - 4, w, 9);
		drawRulerBar(ruler);
		render.end();
		hRulerX = ruler.x;
		hudDrawn.ruler = ruler.x + " " + ruler.startText + " " + ruler.endText;
	}
}

function weatherDate(seconds) {
	if (!Number.isFinite(seconds) || seconds <= 0)
		return null;
	const date = new Date(seconds * 1000);
	return Number.isFinite(date.getTime()) ? date : null;
}

function wireNumber(field) {
	return field === undefined || field === "" ? NaN : Number(field);
}

// Fields from the phone's CSV payload: lat,lon,updatedAt,temp,code,utcOffset,
// then day,sunrise,sunset triples in Unix seconds.
function parseWeather(fields) {
	const temp = wireNumber(fields[3]);
	const code = wireNumber(fields[4]);
	if (!Number.isFinite(temp) || !moodFor(code))
		return null;
	// Unix timestamps remain UTC; only calendar-day matching uses the location offset.
	const utcOffset = wireNumber(fields[5]);
	const offset = Number.isFinite(utcOffset) ? utcOffset : 0;
	const today = Math.floor((Date.now() / 1000 + offset) / 86400);
	const solarDays = [];
	for (let i = 6; i < fields.length && solarDays.length < 4; i += 3) {
		const time = wireNumber(fields[i]);
		if (!Number.isFinite(time))
			continue;
		const stamp = Math.floor((time + offset) / 86400);
		// Retain yesterday's sunset for a fresh launch or refresh before dawn.
		if (stamp < today - 1)
			continue;
		solarDays.push({
			day: stamp,
			sunrise: weatherDate(wireNumber(fields[i + 1])),
			sunset: weatherDate(wireNumber(fields[i + 2])),
		});
	}
	return {
		// Already in the unit chosen in the phone settings.
		temp: Math.round(temp),
		code,
		utcOffset: offset,
		solarDays,
	};
}

function validCoordinates(lat, lon) {
	return Number.isFinite(lat) && Math.abs(lat) <= 90 && Number.isFinite(lon) && Math.abs(lon) <= 180;
}

function weatherFailed() {
	if (!state.weather)
		state.status = "offline";
	else if (Date.now() - state.updatedAt >= 7200000)
		state.status = "stale";
	if (state.lat === null)
		defaultGlobe = true;
	drawScreen();
}

function applyPayload(text) {
	if (text === storedPayload && storedHasStamp && state.weather !== null && hValid) {
		const nextStatus = Date.now() - state.updatedAt >= 7200000 ? "stale" : "ready";
		if (nextStatus !== state.status) {
			state.status = nextStatus;
			drawScreen();
			return true;
		}
		return false;
	}
	const fields = String(text).split(",");
	if (fields.length < 2) {
		weatherFailed();
		return true;
	}
	const lat = wireNumber(fields[0]);
	const lon = wireNumber(fields[1]);
	if (!validCoordinates(lat, lon)) {
		weatherFailed();
		return true;
	}
	state.lat = lat;
	state.lon = lon;
	clearStartupTimers();
	const parsed = parseWeather(fields);
	if (!parsed) {
		weatherFailed();
		return true;
	}
	state.weather = parsed;
	const fetchedAt = wireNumber(fields[2]);
	const hasStamp = Number.isFinite(fetchedAt) && fetchedAt > 0;
	state.updatedAt = hasStamp ? fetchedAt : Date.now();
	state.status = Date.now() - state.updatedAt >= 7200000 ? "stale" : "ready";
	drawScreen();
	storePayload(text, hasStamp);
	return true;
}

// The last good payload survives relaunches, so returning to the face does not
// wait on the phone. Storage can be missing (tests) or fail; both are harmless.
const STORE_KEY = "wx";
let storedPayload = null;
let storedHasStamp = false;

function storePayload(text, hasStamp) {
	storedHasStamp = !!hasStamp;
	if (text === storedPayload)
		return;
	storedPayload = text;
	try {
		localStorage.setItem(STORE_KEY, text);
	} catch (e) {
	}
}

function restorePayload() {
	if (state.lat !== null)
		return;
	try {
		storedPayload = localStorage.getItem(STORE_KEY);
	} catch (e) {
		return;
	}
	if (storedPayload)
		applyPayload(storedPayload);
}

// The theme is kept on the watch too, so a relaunch paints in it before the
// phone connects.
const THEME_KEY = "th";

function applyTheme(index, stored, deferDraw) {
	const next = THEMES[index];
	if (!next || next === theme)
		return false;
	theme = next;
	globeDrawn.step = -1;
	invalidateHud();
	if (stored)
		return true;
	if (!deferDraw)
		drawScreen();
	try {
		localStorage.setItem(THEME_KEY, String(index));
	} catch (e) {
	}
	return true;
}

function restoreTheme() {
	try {
		applyTheme(Number(localStorage.getItem(THEME_KEY)), true);
	} catch (e) {
	}
}

function requestRefresh() {
	if (!phoneWritable)
		return;
	try {
		phone.write(new Map([["CMD", 1]]));
	} catch (e) {
		console.log("refresh " + e);
	}
}

let defaultTimer = null;
let failTimer = null;

function clearStartupTimers() {
	if (defaultTimer !== null) {
		clearTimeout(defaultTimer);
		defaultTimer = null;
	}
	if (failTimer !== null) {
		clearTimeout(failTimer);
		failTimer = null;
	}
}

watch.addEventListener("minutechange", event => {
	if (state.weather && Date.now() - state.updatedAt >= 7200000)
		state.status = "stale";
	drawScreen(event);
});
watch.addEventListener("resize", event => {
	globeDrawn.step = -1;
	invalidateHud();
	drawScreen(event);
});
watch.addEventListener("hourchange", requestRefresh);
restoreTheme();
drawScreen();
setTimeout(restorePayload, 0);
defaultTimer = setTimeout(() => {
	defaultTimer = null;
	if (state.lat === null) {
		defaultGlobe = true;
		drawScreen();
	}
}, 2000);
failTimer = setTimeout(() => {
	failTimer = null;
	if (state.lat === null)
		weatherFailed();
}, 30000);
