var sendTries = 0;
var lastPayload = null;
var lastTheme = -1;
var lastFlags = -1;
var sending = false;
var retryTimer = null;
var delivered = false;
var wxGen = 0;
var locGen = 0;
var geocodeGen = 0;
var activeWxXhr = null;
var activeGeocodeXhr = null;
var stillChecks = 0;
var moving = false;
var CACHE_KEY = "wx2";
var ACK_KEY = "ack1";
var CACHE_FRESH_MS = 15 * 60 * 1000;
var LAUNCH_FRESH_MS = 50 * 60 * 1000;
var MOVE_CHECK_MS = 20 * 60 * 1000;
var MOVING_CHECK_MS = 10 * 60 * 1000;
var IDLE_MOVE_CHECK_MS = 30 * 60 * 1000;
var LOC_CHECK_KEY = "loc1";
var RELAUNCH_LOC_MS = 10 * 60 * 1000;
var SETTINGS_KEY = "cfg1";
var RAIN_GAP_MERGE_SEC = 45 * 60;
var MAX_RAIN_SPANS = 8;

var THEMES = ["classic", "black", "white", "gray", "black-gray"];
var BATTERY_MODES = ["always", "low", "off"];

function isNum(v) {
	return typeof v === "number" && isFinite(v);
}

function validLatLon(lat, lon) {
	return isNum(lat) && isNum(lon) && Math.abs(lat) <= 90 && Math.abs(lon) <= 180;
}

function parseFixedCoords(text) {
	if (typeof text !== "string")
		return null;
	var m = text.trim().match(/^([+-]?\d+(?:\.\d+)?)\s*,\s*([+-]?\d+(?:\.\d+)?)$/);
	if (!m)
		return null;
	var lat = Number(m[1]);
	var lon = Number(m[2]);
	if (!validLatLon(lat, lon))
		return null;
	return { lat: lat, lon: lon, label: lat.toFixed(2) + ", " + lon.toFixed(2) };
}

function readSettings() {
	try {
		var saved = JSON.parse(localStorage.getItem(SETTINGS_KEY));
		var loc = saved && saved.loc && validLatLon(saved.loc.lat, saved.loc.lon)
			? { lat: saved.loc.lat, lon: saved.loc.lon, label: typeof saved.loc.label === "string" ? saved.loc.label : "" }
			: null;
		return {
			units: saved && saved.units === "C" ? "C" : "F",
			theme: saved && THEMES.indexOf(saved.theme) >= 0 ? saved.theme : "classic",
			battery: saved && BATTERY_MODES.indexOf(saved.battery) >= 0 ? saved.battery : "always",
			moon: !saved || saved.moon !== false,
			rain: !saved || saved.rain !== false,
			btVibe: !!(saved && saved.btVibe === true),
			btIcon: !saved || saved.btIcon !== false,
			loc: loc
		};
	} catch (e) {
		return { units: "F", theme: "classic", battery: "always", moon: true, rain: true, btVibe: false, btIcon: true, loc: null };
	}
}

function settingsFlags(s) {
	var flags = BATTERY_MODES.indexOf(s.battery);
	if (flags < 0) flags = 0;
	if (!s.moon) flags |= 4;
	if (!s.rain) flags |= 8;
	if (s.btVibe) flags |= 16;
	if (!s.btIcon) flags |= 32;
	return flags;
}

function wireNum(value) {
	return typeof value === "number" && isFinite(value) ? String(value) : "";
}

// Open-Meteo is fetched and cached in °F; the chosen unit is applied on the
// way to the watch, so switching units just resends the cache.
function wireTemp(fahrenheit) {
	if (typeof fahrenheit !== "number" || !isFinite(fahrenheit) || readSettings().units !== "C")
		return fahrenheit;
	return Math.round((fahrenheit - 32) * 50 / 9) / 10;
}

// Flat CSV the watch can split without building JSON objects:
// lat,lon,updatedAt,temp,code,utcOffset[,day,sunrise,sunset]...[;start-end,start-end...]
// ("" = missing, "E" = error; optional ";" trailer holds merged wet spans in Unix seconds).
function wirePayload(data) {
	if (!data || data.error)
		return "E";
	var weather = data.weather || {};
	var current = weather.current || {};
	var daily = weather.daily || {};
	var out = [wireNum(data.lat), wireNum(data.lon), wireNum(data.updatedAt),
		wireNum(wireTemp(current.temperature_2m)), wireNum(current.weather_code), wireNum(weather.utc_offset_seconds)];
	var time = Array.isArray(daily.time) ? daily.time : [];
	var sunrise = Array.isArray(daily.sunrise) ? daily.sunrise : [];
	var sunset = Array.isArray(daily.sunset) ? daily.sunset : [];
	for (var i = 0; i < time.length; i++)
		out.push(wireNum(time[i]), wireNum(sunrise[i]), wireNum(sunset[i]));
	var csv = out.join(",");
	var rain = Array.isArray(weather.rain) ? weather.rain : [];
	var spans = [];
	for (var j = 0; j < rain.length && spans.length < MAX_RAIN_SPANS; j++) {
		var span = rain[j];
		if (Array.isArray(span) && isNum(span[0]) && isNum(span[1]) && span[1] > span[0])
			spans.push(Math.round(span[0]) + "-" + Math.round(span[1]));
	}
	return spans.length ? csv + ";" + spans.join(",") : csv;
}

function sendToWatch(data) {
	var payload = data === null ? null : typeof data === "string" ? data : wirePayload(data);
	var settings = readSettings();
	var themeIndex = THEMES.indexOf(settings.theme);
	var flags = settingsFlags(settings);
	if (payload !== lastPayload || themeIndex !== lastTheme || flags !== lastFlags)
		sendTries = 0;
	lastPayload = payload;
	lastTheme = themeIndex;
	lastFlags = flags;
	retryTimer = clearTimer(retryTimer);
	if (sending)
		return;
	sending = true;
	sendTries += 1;
	var outgoing = lastPayload;
	var outgoingTheme = lastTheme;
	var outgoingFlags = lastFlags;
	var msg = { THEME: outgoingTheme, FLAGS: outgoingFlags };
	if (outgoing !== null)
		msg.PAYLOAD = outgoing;
	// Theme and display flags ride along with every payload (or go alone before any payload).
	Pebble.sendAppMessage(msg, function () {
		sending = false;
		sendTries = 0;
		retryTimer = clearTimer(retryTimer);
		if (outgoing !== null && outgoing !== "E")
			delivered = true;
		if (outgoing !== "E")
			writeAck(outgoing, outgoingTheme, outgoingFlags);
		if (lastPayload !== outgoing || lastTheme !== outgoingTheme || lastFlags !== outgoingFlags)
			sendToWatch(lastPayload);
	}, function () {
		sending = false;
		console.log("pkjs send fail " + sendTries);
		if (sendTries < 6) {
			retryTimer = clearTimer(retryTimer);
			retryTimer = setTimeout(function () {
				retryTimer = null;
				sendToWatch(lastPayload);
			}, 2000 * (1 << (sendTries - 1)));
		}
	});
}

function readCache() {
	try {
		var data = JSON.parse(localStorage.getItem(CACHE_KEY));
		if (!data || !validLatLon(data.lat, data.lon) || !data.weather)
			return null;
		return data;
	} catch (e) {
		return null;
	}
}

function writeCache(data) {
	try {
		localStorage.setItem(CACHE_KEY, JSON.stringify(data));
	} catch (e) {}
}

function cacheFresh(cache, windowMs) {
	var limit = windowMs === undefined ? CACHE_FRESH_MS : windowMs;
	if (!cache || !isNum(cache.updatedAt))
		return false;
	var age = Date.now() - cache.updatedAt;
	return age >= 0 && age < limit;
}

function readAck() {
	try {
		var saved = JSON.parse(localStorage.getItem(ACK_KEY));
		if (!saved || typeof saved.t !== "number")
			return null;
		return {
			p: saved.p === undefined ? null : saved.p,
			t: saved.t,
			f: typeof saved.f === "number" ? saved.f : 0
		};
	} catch (e) {
		return null;
	}
}

function writeAck(payload, themeIndex, flags) {
	try {
		localStorage.setItem(ACK_KEY, JSON.stringify({ p: payload, t: themeIndex, f: flags || 0 }));
	} catch (e) {}
}

function readLastCheck() {
	try {
		var t = Number(localStorage.getItem(LOC_CHECK_KEY));
		return isFinite(t) ? t : 0;
	} catch (e) {
		return 0;
	}
}

function writeLastCheck(t) {
	try {
		localStorage.setItem(LOC_CHECK_KEY, String(t));
	} catch (e) {}
}

// With a location but no forecast, the watch can still work out sunrise and
// sunset itself, so send the place rather than a bare error.
function fail(reason, lat, lon) {
	console.log("pkjs fail " + reason);
	if (delivered)
		return;
	if (validLatLon(lat, lon))
		sendToWatch(lat + "," + lon);
	else
		sendToWatch({ error: 1 });
}

// Reduce Open-Meteo hourly precipitation into merged [start, end] Unix-second
// spans. Open-Meteo hourly precipitation is the sum over the preceding hour
// [t - step, t]. Gaps <= 45 min join so showery periods don't become a barcode.
function extractRainSpans(hourly) {
	if (!hourly || !Array.isArray(hourly.time) || !Array.isArray(hourly.precipitation))
		return [];
	var time = hourly.time;
	var precip = hourly.precipitation;
	var prob = Array.isArray(hourly.precipitation_probability) ? hourly.precipitation_probability : [];
	var spans = [];
	for (var i = 0; i < time.length; i++) {
		var t = time[i];
		var p = precip[i];
		var pr = prob[i];
		if (!isNum(t) || !isNum(p))
			continue;
		var wet = p >= 0.2 || (p > 0 && isNum(pr) && pr >= 40);
		if (!wet)
			continue;
		var prevT = i > 0 ? time[i - 1] : NaN;
		var step = (isNum(prevT) && t > prevT && t - prevT <= 7200) ? (t - prevT) : 3600;
		var start = t - step;
		var end = t;
		if (start <= 0 || end <= start)
			continue;
		if (spans.length && start - spans[spans.length - 1][1] <= RAIN_GAP_MERGE_SEC) {
			if (end > spans[spans.length - 1][1])
				spans[spans.length - 1][1] = end;
		} else {
			spans.push([start, end]);
		}
	}
	while (spans.length > MAX_RAIN_SPANS) {
		var bestIdx = 0;
		var bestGap = Infinity;
		for (var k = 0; k + 1 < spans.length; k++) {
			var gap = spans[k + 1][0] - spans[k][1];
			if (gap < bestGap) {
				bestGap = gap;
				bestIdx = k;
			}
		}
		if (spans[bestIdx + 1][1] > spans[bestIdx][1])
			spans[bestIdx][1] = spans[bestIdx + 1][1];
		spans.splice(bestIdx + 1, 1);
	}
	return spans;
}

function slimWeather(data) {
	var current = data.current || {};
	var daily = data.daily || {};
	var out = {
		current: {
			temperature_2m: current.temperature_2m,
			weather_code: current.weather_code
		},
		utc_offset_seconds: data.utc_offset_seconds,
		daily: {
			time: daily.time,
			sunrise: daily.sunrise,
			sunset: daily.sunset
		}
	};
	var rain = extractRainSpans(data.hourly);
	if (rain.length)
		out.rain = rain;
	return out;
}

function fetchWeather(lat, lon) {
	console.log("pkjs weather " + lat + "," + lon);
	var gen = ++wxGen;
	if (activeWxXhr && typeof activeWxXhr.abort === "function") {
		try { activeWxXhr.abort(); } catch (e) {}
	}
	// Open-Meteo forecast API, CC BY 4.0: https://open-meteo.com/
	var url = "https://api.open-meteo.com/v1/forecast"
		+ "?latitude=" + lat
		+ "&longitude=" + lon
		+ "&current=temperature_2m,weather_code"
		+ "&hourly=precipitation,precipitation_probability"
		+ "&daily=sunrise,sunset"
		+ "&timeformat=unixtime&timezone=auto"
		+ "&temperature_unit=fahrenheit&forecast_days=2&past_days=1";
	var xhr = new XMLHttpRequest();
	activeWxXhr = xhr;
	xhr.open("GET", url, true);
	xhr.timeout = 15000;
	xhr.onload = function () {
		if (activeWxXhr === xhr)
			activeWxXhr = null;
		if (gen !== wxGen)
			return;
		if (xhr.status < 200 || xhr.status > 299) {
			fail("wx http " + xhr.status, lat, lon);
			return;
		}
		try {
			var raw = JSON.parse(xhr.responseText);
			if (!raw || raw.error || !raw.current ||
					!isNum(raw.current.temperature_2m) || !isNum(raw.current.weather_code)) {
				fail("wx invalid", lat, lon);
				return;
			}
			var data = {
				lat: lat,
				lon: lon,
				updatedAt: Date.now(),
				weather: slimWeather(raw)
			};
			writeCache(data);
			sendToWatch(data);
		} catch (e) {
			fail("wx json " + e, lat, lon);
		}
	};
	xhr.onerror = function () {
		if (activeWxXhr === xhr)
			activeWxXhr = null;
		if (gen !== wxGen)
			return;
		fail("wx net", lat, lon);
	};
	xhr.ontimeout = function () {
		if (activeWxXhr === xhr)
			activeWxXhr = null;
		if (gen !== wxGen)
			return;
		fail("wx timeout", lat, lon);
	};
	xhr.send();
}

function ipLocate() {
	console.log("pkjs ip locate");
	var gen = ++wxGen;
	// GeoJS IP geolocation, HTTPS, no API key: https://www.geojs.io/
	var xhr = new XMLHttpRequest();
	xhr.open("GET", "https://get.geojs.io/v1/ip/geo.json", true);
	xhr.timeout = 10000;
	xhr.onload = function () {
		if (gen !== wxGen)
			return;
		if (xhr.status < 200 || xhr.status > 299) {
			fail("ip http " + xhr.status);
			return;
		}
		try {
			var data = JSON.parse(xhr.responseText);
			var rawLat = data && data.latitude;
			var rawLon = data && data.longitude;
			var lat = rawLat === "" || rawLat == null ? NaN : +rawLat;
			var lon = rawLon === "" || rawLon == null ? NaN : +rawLon;
			if (!validLatLon(lat, lon)) {
				fail("ip json");
				return;
			}
			console.log("pkjs ip " + lat + "," + lon);
			fetchWeather(lat, lon);
		} catch (e) {
			fail("ip parse " + e);
		}
	};
	xhr.onerror = function () {
		if (gen !== wxGen)
			return;
		fail("ip net");
	};
	xhr.ontimeout = function () {
		if (gen !== wxGen)
			return;
		fail("ip timeout");
	};
	xhr.send();
}

// About 2 km. Inside this box a new fix would not change the forecast grid.
function samePlace(aLat, aLon, bLat, bLon) {
	var dLon = ((aLon - bLon) % 360 + 540) % 360 - 180;
	return Math.abs(aLat - bLat) < 0.02 && Math.abs(dLon) < 0.02;
}

function approxDistM(aLat, aLon, bLat, bLon) {
	var dLat = (aLat - bLat) * 111320;
	var dLon = (((aLon - bLon) % 360 + 540) % 360 - 180) * 111320 * Math.cos((aLat + bLat) * Math.PI / 360);
	return Math.sqrt(dLat * dLat + dLon * dLon);
}

function clearTimer(id) {
	if (id !== null && typeof clearTimeout === "function")
		clearTimeout(id);
	return null;
}

// Some phones ignore maximumAge and hand back an old position with a tight
// accuracy, which would pin the forecast to where the phone used to be. Only a
// plausible millisecond timestamp is trusted; the emulator sends a wrapped one.
function readFix(pos, maxAge) {
	var coords = pos && pos.coords;
	if (!coords || !validLatLon(coords.latitude, coords.longitude))
		return null;
	var stamp = pos.timestamp;
	if (isNum(stamp) && stamp > 1e12 && Date.now() - stamp > maxAge + 60000)
		return null;
	var accuracy = coords.accuracy;
	return {
		lat: coords.latitude,
		lon: coords.longitude,
		accuracy: isNum(accuracy) && accuracy >= 0 ? accuracy : 1e9
	};
}

// A network fix starts the forecast quickly. A fresh GPS fix replaces it when
// the phone reports a tighter accuracy and the point has moved. A light check
// only takes the network fix, and runs GPS only when that fix clearly leaves
// the cached place beyond its own uncertainty radius.
function locateThenWeather(light) {
	var myLocGen = ++locGen;
	var fixed = readSettings().loc;
	var cache = readCache();
	if (fixed) {
		writeLastCheck(Date.now());
		if (!cache || !samePlace(cache.lat, cache.lon, fixed.lat, fixed.lon) || !light)
			fetchWeather(fixed.lat, fixed.lon);
		return;
	}
	var published = null;
	var finished = false;
	var best = null;
	var pending = 0;
	var fineStarted = false;
	var fineTimer = null;
	var giveUpTimer = null;

	function stale() {
		return myLocGen !== locGen || !!readSettings().loc;
	}

	function publish(fix) {
		giveUpTimer = clearTimer(giveUpTimer);
		if (stale())
			return;
		if (published && samePlace(published.lat, published.lon, fix.lat, fix.lon))
			return;
		if (!published && cache && samePlace(cache.lat, cache.lon, fix.lat, fix.lon)) {
			published = fix;
			stillChecks++;
			moving = false;
			return;
		}
		published = fix;
		stillChecks = 0;
		moving = !!cache;
		fetchWeather(fix.lat, fix.lon);
	}

	function giveUp() {
		giveUpTimer = null;
		if (finished || published || stale())
			return;
		finished = true;
		if (!cache)
			ipLocate();
	}

	function note(fix) {
		pending--;
		if (stale())
			return;
		if (fix && (!best || fix.accuracy < best.accuracy))
			best = fix;
		// 1500 m is already inside a forecast cell, so don't wait on GPS.
		var ready = best && (best.accuracy <= 1500 || !cache || pending === 0);
		if (ready)
			publish(best);
		else if (pending === 0 && !published)
			giveUp();
	}

	function ask(high, timeout, maxAge) {
		pending++;
		navigator.geolocation.getCurrentPosition(function (pos) {
			if (stale()) {
				pending--;
				return;
			}
			var fix = readFix(pos, maxAge);
			console.log("pkjs " + (high ? "gps " : "net ")
				+ (fix ? fix.lat + "," + fix.lon + " ±" + Math.round(fix.accuracy) : "bad"));
			var settled = false;
			var likelyMoved = false;
			if (!high && cache && fix) {
				var same = samePlace(cache.lat, cache.lon, fix.lat, fix.lon);
				if (fix.accuracy <= 1500)
					settled = true;
				else if (!same) {
					if (approxDistM(cache.lat, cache.lon, fix.lat, fix.lon) > fix.accuracy)
						likelyMoved = true;
					else if (light) {
						// Cached place is still inside this coarse cell fix's error radius.
						settled = true;
						stillChecks++;
						moving = false;
						fix = null;
					}
				} else if (light) {
					settled = true;
				}
			}
			if (settled) {
				fineStarted = true;
				fineTimer = clearTimer(fineTimer);
			}
			if (!high && !settled && (!light || likelyMoved))
				startFine();
			note(fix);
		}, function (err) {
			if (stale()) {
				pending--;
				return;
			}
			console.log("pkjs " + (high ? "gps fail " : "net fail ")
				+ (err && err.code) + " " + (err && err.message));
			if (!high && !light)
				startFine();
			note(null);
		}, { enableHighAccuracy: high, timeout: timeout, maximumAge: maxAge });
	}

	function startFine() {
		fineTimer = clearTimer(fineTimer);
		if (fineStarted || stale())
			return;
		fineStarted = true;
		ask(true, 20000, 0);
	}

	if (!navigator.geolocation) {
		giveUp();
		return;
	}
	writeLastCheck(Date.now());
	light = light && !!cache;
	ask(false, 5000, light ? 120000 : 60000);
	if (light)
		return;
	fineTimer = setTimeout(startFine, 5000);
	if (!cache)
		giveUpTimer = setTimeout(giveUp, 27000);
}

// Watchfaces relaunch after every notification or menu visit. A fresh
// forecast only needs a cheap check that the phone hasn't moved; a stale one
// is refetched for the cached place while the new fix comes in.
function refresh(windowMs) {
	var fixed = readSettings().loc;
	var cache = readCache();
	if (fixed) {
		if (!cache || !samePlace(cache.lat, cache.lon, fixed.lat, fixed.lon) || !cacheFresh(cache, windowMs))
			fetchWeather(fixed.lat, fixed.lon);
		return;
	}
	if (cacheFresh(cache, windowMs)) {
		locateThenWeather(true);
		return;
	}
	if (cache)
		fetchWeather(cache.lat, cache.lon);
	locateThenWeather(false);
}

function nextMoveDelay() {
	if (moving)
		return MOVING_CHECK_MS;
	var hour = new Date().getHours();
	if (hour < 6 || stillChecks >= 2)
		return IDLE_MOVE_CHECK_MS;
	return MOVE_CHECK_MS;
}

// The watch asks hourly for weather; the phone takes cheap network move checks
// in between, backing off to 30 minutes when stationary or overnight.
function scheduleMoveCheck() {
	setTimeout(function () {
		locateThenWeather(true);
		scheduleMoveCheck();
	}, nextMoveDelay());
}

function syncOnLaunch(forceReplay) {
	var cache = readCache();
	var settings = readSettings();
	var themeIndex = THEMES.indexOf(settings.theme);
	var flags = settingsFlags(settings);
	if (cache) {
		var cachedWire = wirePayload(cache);
		var ack = readAck();
		if (forceReplay || !ack || ack.p !== cachedWire || ack.t !== themeIndex || ack.f !== flags)
			sendToWatch(cache);
		else {
			lastPayload = cachedWire;
			lastTheme = themeIndex;
			lastFlags = flags;
			delivered = true;
		}
	} else if (forceReplay) {
		sendToWatch(null);
	} else {
		var ackOnly = readAck();
		if (ackOnly && (ackOnly.t !== themeIndex || ackOnly.f !== flags))
			sendToWatch(null);
	}
	if (settings.loc && (!cache || !samePlace(cache.lat, cache.lon, settings.loc.lat, settings.loc.lon)))
		fetchWeather(settings.loc.lat, settings.loc.lon);
	else if (!cacheFresh(cache, LAUNCH_FRESH_MS))
		refresh(LAUNCH_FRESH_MS);
	else if (Date.now() - readLastCheck() >= RELAUNCH_LOC_MS)
		locateThenWeather(true);
}

Pebble.addEventListener("ready", function () {
	console.log("pkjs ready");
	syncOnLaunch(false);
	scheduleMoveCheck();
});

Pebble.addEventListener("appmessage", function (e) {
	var cmd = e.payload && e.payload.CMD;
	if (!cmd)
		return;
	if (cmd === 2) {
		syncOnLaunch(true);
		return;
	}
	refresh(CACHE_FRESH_MS);
});

function escapeHtml(text) {
	return String(text || "").replace(/&/g, "&amp;").replace(/</g, "&lt;")
		.replace(/>/g, "&gt;").replace(/"/g, "&quot;");
}

function cancelGeocode() {
	geocodeGen++;
	if (activeGeocodeXhr && typeof activeGeocodeXhr.abort === "function") {
		try { activeGeocodeXhr.abort(); } catch (e) {}
	}
	activeGeocodeXhr = null;
}

function geocodeAndFetch(query) {
	cancelGeocode();
	var gen = geocodeGen;
	var xhr = new XMLHttpRequest();
	activeGeocodeXhr = xhr;
	var url = "https://geocoding-api.open-meteo.com/v1/search?name="
		+ encodeURIComponent(query) + "&count=1&format=json";
	xhr.open("GET", url, true);
	xhr.timeout = 10000;
	xhr.onload = function () {
		if (activeGeocodeXhr === xhr)
			activeGeocodeXhr = null;
		if (gen !== geocodeGen)
			return;
		if (xhr.status < 200 || xhr.status > 299)
			return;
		try {
			var res = JSON.parse(xhr.responseText);
			var hit = res && Array.isArray(res.results) && res.results[0];
			if (!hit || !validLatLon(hit.latitude, hit.longitude))
				return;
			var label = (typeof hit.name === "string" && hit.name ? hit.name : query)
				+ (hit.admin1 ? ", " + hit.admin1 : hit.country_code ? ", " + hit.country_code : "");
			// Re-read current settings so concurrent edits to theme/units/flags aren't clobbered.
			var cur = readSettings();
			cur.loc = { lat: hit.latitude, lon: hit.longitude, label: label };
			try { localStorage.setItem(SETTINGS_KEY, JSON.stringify(cur)); } catch (e) {}
			locGen++;
			fetchWeather(hit.latitude, hit.longitude);
		} catch (e) {}
	};
	xhr.onerror = function () {
		if (activeGeocodeXhr === xhr)
			activeGeocodeXhr = null;
		console.log("pkjs geocode net fail");
	};
	xhr.ontimeout = function () {
		if (activeGeocodeXhr === xhr)
			activeGeocodeXhr = null;
		console.log("pkjs geocode timeout");
	};
	xhr.send();
}

function settingsPage(settings) {
	function radio(name, value, label) {
		return '<label><input type="radio" name="' + name + '" value="' + value + '"'
			+ (settings[name] === value ? " checked" : "") + '> ' + label + '</label>';
	}
	function toggle(id, checked, label) {
		return '<label><input type="checkbox" id="' + id + '"'
			+ (checked ? " checked" : "") + '> ' + label + '</label>';
	}
	var locVal = settings.loc ? (settings.loc.label || (settings.loc.lat + ", " + settings.loc.lon)) : "";
	var html = '<!DOCTYPE html><html><head><meta charset="utf-8">'
		+ '<meta name="viewport" content="width=device-width,initial-scale=1">'
		+ '<title>Yearlight</title><style>'
		+ ':root{color-scheme:light dark;--bg:#f4f3f4;--card:#fff;--ink:#111;--muted:#666;--line:#ddd;--accent:#0a58ca}'
		+ '@media (prefers-color-scheme:dark){:root{--bg:#111;--card:#1d1d1f;--ink:#f2f2f2;--muted:#9a9a9a;--line:#333;--accent:#4d8dff}}'
		+ '*{box-sizing:border-box}'
		+ 'body{margin:0;padding:24px 16px;background:var(--bg);color:var(--ink);font:17px -apple-system,system-ui,sans-serif}'
		+ 'h1{font-size:22px;margin:0}'
		+ '.label{margin:20px 4px 8px;color:var(--muted);font-size:13px;text-transform:uppercase;letter-spacing:.04em}'
		+ '.card{background:var(--card);border-radius:12px;padding:0 16px}'
		+ '.card label{display:block;padding:14px 0;font-size:18px}.card label+label{border-top:1px solid var(--line)}'
		+ 'input[type=radio],input[type=checkbox]{width:20px;height:20px;margin:0 10px 0 0;vertical-align:-3px;accent-color:var(--accent)}'
		+ 'input[type=text]{width:100%;margin:12px 0;padding:10px 12px;border:1px solid var(--line);border-radius:8px;background:var(--bg);color:var(--ink);font:16px -apple-system,system-ui,sans-serif}'
		+ '.hint{margin:6px 4px 0;color:var(--muted);font-size:13px}'
		+ 'button{display:block;width:100%;margin-top:24px;padding:14px;border:0;border-radius:12px;background:var(--accent);color:#fff;font:600 18px -apple-system,system-ui,sans-serif}'
		+ '</style></head><body><h1>Yearlight</h1><div class="label">Temperature</div><div class="card">'
		+ radio("units", "F", "Fahrenheit (°F)") + radio("units", "C", "Celsius (°C)")
		+ '</div><div class="label">Theme</div><div class="card">'
		+ radio("theme", "classic", "Classic") + radio("theme", "black", "All black")
		+ radio("theme", "white", "All white") + radio("theme", "gray", "Gray")
		+ radio("theme", "black-gray", "Black & gray")
		+ '</div><div class="label">Battery</div><div class="card">'
		+ radio("battery", "always", "Always show")
		+ radio("battery", "low", "Low (≤20%) & charging")
		+ radio("battery", "off", "Off")
		+ '</div><div class="label">Display &amp; Alerts</div><div class="card">'
		+ toggle("moon", settings.moon, "Moon on globe")
		+ toggle("rain", settings.rain, "Rain on solar ruler")
		+ toggle("btIcon", settings.btIcon, "Bluetooth disconnect icon")
		+ toggle("btVibe", settings.btVibe, "Vibrate on disconnect")
		+ '</div><div class="label">Location (Optional)</div><div class="card">'
		+ '<input type="text" id="locQuery" placeholder="Auto (GPS / IP) — or city / lat, lon" value="' + escapeHtml(locVal) + '">'
		+ '</div><div class="hint">Leave blank for automatic GPS/IP location.</div>'
		+ '<button id="save">Save</button><script>'
		+ 'function pick(n){return document.querySelector("input[name="+n+"]:checked").value;}'
		+ 'function chk(id){return document.getElementById(id).checked;}'
		+ 'document.getElementById("save").onclick=function(){'
		+ 'location.href="pebblejs://close#"+encodeURIComponent(JSON.stringify({'
		+ 'units:pick("units"),theme:pick("theme"),battery:pick("battery"),'
		+ 'moon:chk("moon"),rain:chk("rain"),btIcon:chk("btIcon"),btVibe:chk("btVibe"),'
		+ 'locQuery:document.getElementById("locQuery").value.trim()}));};'
		+ '</script></body></html>';
	return "data:text/html;charset=utf-8," + encodeURIComponent(html);
}

Pebble.addEventListener("showConfiguration", function () {
	Pebble.openURL(settingsPage(readSettings()));
});

Pebble.addEventListener("webviewclosed", function (e) {
	var chosen;
	try {
		chosen = JSON.parse(decodeURIComponent(e && e.response || ""));
	} catch (err) {
		return;
	}
	if (!chosen || (chosen.units !== "C" && chosen.units !== "F"))
		return;
	var prev = readSettings();
	var next = {
		units: chosen.units,
		theme: THEMES.indexOf(chosen.theme) >= 0 ? chosen.theme : prev.theme,
		battery: BATTERY_MODES.indexOf(chosen.battery) >= 0 ? chosen.battery : prev.battery,
		moon: typeof chosen.moon === "boolean" ? chosen.moon : prev.moon,
		rain: typeof chosen.rain === "boolean" ? chosen.rain : prev.rain,
		btVibe: typeof chosen.btVibe === "boolean" ? chosen.btVibe : prev.btVibe,
		btIcon: typeof chosen.btIcon === "boolean" ? chosen.btIcon : prev.btIcon,
		loc: prev.loc
	};
	var locChanged = false;
	var geocodeQuery = null;
	if (typeof chosen.locQuery === "string") {
		var q = chosen.locQuery.trim();
		if (!q) {
			if (prev.loc) {
				next.loc = null;
				locChanged = true;
			}
		} else {
			var prevLabel = prev.loc ? (prev.loc.label || (prev.loc.lat + ", " + prev.loc.lon)) : "";
			if (q !== prevLabel) {
				var coords = parseFixedCoords(q);
				if (coords) {
					next.loc = coords;
					locChanged = true;
				} else {
					geocodeQuery = q;
				}
			}
		}
	}
	try {
		localStorage.setItem(SETTINGS_KEY, JSON.stringify(next));
	} catch (err) {}
	var cache = readCache();
	if (cache)
		sendToWatch(cache);
	else
		sendToWatch(lastPayload);
	if (geocodeQuery) {
		geocodeAndFetch(geocodeQuery);
	} else {
		if (locChanged) {
			cancelGeocode();
			locGen++;
			refresh(0);
		} else if (typeof chosen.locQuery === "string") {
			cancelGeocode();
		}
	}
});
