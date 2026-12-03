const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const vm = require('node:vm');
const path = require('node:path');

const OPEN_METEO = {
  latitude: 30, longitude: -97, generationtime_ms: 0.1, utc_offset_seconds: -18000,
  timezone: 'America/Chicago', timezone_abbreviation: 'GMT-5', elevation: 149,
  current_units: {time: 'unixtime', interval: 'seconds', temperature_2m: '°F', weather_code: 'wmo code'},
  current: {time: 1789055100, interval: 900, temperature_2m: 87.7, weather_code: 1},
  daily_units: {time: 'unixtime', sunrise: 'unixtime', sunset: 'unixtime'},
  daily: {
    time: [1, 2, 3],
    sunrise: [10, 20, 30],
    sunset: [11, 21, 31],
    temperature_2m_max: [90, 91, 92],
    temperature_2m_min: [70, 71, 72],
  },
};

function loadPkjs(options = {}) {
  const store = new Map(Object.entries(options.store || {}));
  const xhrs = [];
  const sent = [];
  const timers = [];
  const opened = [];
  const listeners = {};
  class XMLHttpRequest {
    constructor() {
      xhrs.push(this);
    }
    open(method, value) {
      this.method = method;
      this.url = value;
    }
    send() {
      this.sent = true;
    }
  }
  const localStorage = {
    getItem(key) { return store.has(key) ? store.get(key) : null; },
    setItem(key, value) { store.set(key, String(value)); },
  };
  const geo = options.geo === undefined ? undefined : options.geo;
  const context = vm.createContext({
    XMLHttpRequest,
    localStorage,
    Pebble: {
      addEventListener(name, fn) { listeners[name] = fn; },
      sendAppMessage(dict, ok, err) { sent.push({dict, ok, err}); },
      openURL(url) { opened.push(url); },
    },
    navigator: {geolocation: geo},
    console: {log() {}},
    setTimeout(fn, delay) { const t = {fn, delay, cleared: false}; timers.push(t); return timers.length; },
    clearTimeout(id) { if (timers[id - 1]) timers[id - 1].cleared = true; },
    Date: options.Date || Date,
    JSON,
    Math,
    isFinite,
  });
  vm.runInContext(fs.readFileSync(path.join(__dirname, '../src/pkjs/index.js'), 'utf8'), context);
  return {context, xhrs, sent, timers, listeners, store, opened};
}

function payloadOf(entry) {
  return entry.dict.PAYLOAD.split(',');
}

test('phone requests yesterday through tomorrow so a pre-dawn launch has the previous sunset', () => {
  const h = loadPkjs();
  vm.runInContext('fetchWeather(30, -97)', h.context);
  const url = new URL(h.xhrs[0].url);
  assert.equal(url.protocol, 'https:');
  assert.equal(url.hostname, 'api.open-meteo.com');
  assert.equal(url.searchParams.get('past_days'), '1');
  assert.equal(url.searchParams.get('forecast_days'), '2');
  assert.equal(url.searchParams.get('timeformat'), 'unixtime');
  assert.equal(url.searchParams.get('timezone'), 'auto');
  assert.equal(url.searchParams.get('temperature_unit'), 'fahrenheit');
  assert.deepEqual(url.searchParams.get('daily').split(','), ['sunrise', 'sunset']);
  assert.deepEqual(url.searchParams.get('hourly').split(','), ['precipitation', 'precipitation_probability']);
});

test('phone strips unused forecast fields before sending to the watch', () => {
  const h = loadPkjs();
  vm.runInContext('fetchWeather(30, -97)', h.context);
  const xhr = h.xhrs[0];
  xhr.status = 200;
  xhr.responseText = JSON.stringify(OPEN_METEO);
  xhr.onload();
  const [lat, lon, updatedAt, temp, code, offset, ...days] = payloadOf(h.sent[0]);
  assert.deepEqual([lat, lon, temp, code, offset], ['30', '-97', '87.7', '1', '-18000']);
  assert.ok(Number(updatedAt) > 0);
  assert.deepEqual(days, ['1', '10', '11', '2', '20', '21', '3', '30', '31']);
  assert.ok(h.sent[0].dict.PAYLOAD.length < 80, 'flat CSV, no JSON keys');
  assert.equal(JSON.parse(h.store.get('wx2')).lat, 30);
});

test('ready replays the last forecast before waiting on GPS', () => {
  const cache = {lat: 30, lon: -97, updatedAt: 1, weather: {current: {temperature_2m: 70, weather_code: 0}}};
  const h = loadPkjs({
    store: {wx2: JSON.stringify(cache)},
    geo: {
      getCurrentPosition() {},
    },
  });
  h.listeners.ready();
  assert.equal(h.sent.length, 1);
  assert.deepEqual(payloadOf(h.sent[0]).slice(3, 5), ['70', '0']);
  assert.equal(h.xhrs.length, 1);
  assert.match(h.xhrs[0].url, /latitude=30/);
  assert.equal(h.xhrs.some(x => /geojs/.test(x.url)), false);
});

function freshCache() {
  return {lat: 30, lon: -97, updatedAt: Date.now(), weather: {current: {temperature_2m: 70, weather_code: 0}}};
}

test('ready with a fresh forecast only takes a cheap network fix', () => {
  const geo = recordingGeo();
  const h = loadPkjs({store: {wx2: JSON.stringify(freshCache())}, geo});
  h.listeners.ready();
  assert.equal(h.sent.length, 1);
  assert.equal(h.xhrs.length, 0);
  assert.equal(geo.calls.length, 1);
  assert.equal(geo.calls[0].options.enableHighAccuracy, false);
  geo.calls[0].ok(fix(30.001, -97, 3000));
  assert.equal(geo.calls.length, 1, 'still in the same place, so no GPS');
  assert.equal(h.xhrs.length, 0);
  assert.equal(h.timers.some(t => t.delay === 5000), false, 'no GPS timer on a light check');
});

test('a fresh forecast follows the phone once the network fix moves', () => {
  const geo = recordingGeo();
  const h = loadPkjs({store: {wx2: JSON.stringify(freshCache())}, geo});
  h.listeners.ready();
  geo.calls[0].ok(fix(30.3, -97, 3000));
  assert.equal(geo.calls.length, 2);
  assert.equal(geo.calls[1].options.enableHighAccuracy, true);
  assert.equal(h.xhrs.length, 0, 'a loose fix waits on GPS');
  geo.calls[1].ok(fix(30.31, -97.01, 15));
  assert.equal(new URL(h.xhrs[0].url).searchParams.get('latitude'), '30.31');
});

test('a tight network fix in a new place fetches without waiting on GPS', () => {
  const geo = recordingGeo();
  const h = loadPkjs({store: {wx2: JSON.stringify(freshCache())}, geo});
  h.listeners.ready();
  geo.calls[0].ok(fix(30.3, -97, 50));
  assert.equal(new URL(h.xhrs[0].url).searchParams.get('latitude'), '30.3');
});

test('the phone rechecks location periodically while the face runs', () => {
  const geo = recordingGeo();
  const h = loadPkjs({store: {wx2: JSON.stringify(freshCache())}, geo});
  h.listeners.ready();
  const isMoveTimer = t => t.delay === 600000 || t.delay === 1200000 || t.delay === 1800000;
  const tick = h.timers.find(isMoveTimer);
  assert.ok(tick);
  tick.fn();
  assert.equal(geo.calls.length, 2);
  assert.equal(h.timers.filter(isMoveTimer).length, 2, 'reschedules itself');
});

test('the move check stays light even after the 15-minute freshness window', () => {
  const geo = recordingGeo();
  const twentyMinOld = {lat: 30, lon: -97, updatedAt: Date.now() - 20 * 60 * 1000,
    weather: {current: {temperature_2m: 70, weather_code: 0}}};
  const h = loadPkjs({store: {wx2: JSON.stringify(twentyMinOld)}, geo});
  h.listeners.ready();
  const xhrsBefore = h.xhrs.length;
  const geoBefore = geo.calls.length;
  const tick = h.timers.find(t => t.delay === 600000 || t.delay === 1200000 || t.delay === 1800000);
  tick.fn();
  assert.equal(h.xhrs.length, xhrsBefore, 'does not refetch weather while stationary');
  assert.equal(geo.calls.length, geoBefore + 1);
  assert.equal(geo.calls.at(-1).options.enableHighAccuracy, false);
  geo.calls.at(-1).ok(fix(30.001, -97, 3000));
  assert.equal(geo.calls.length, geoBefore + 1, 'does not wake GPS when still in the same place');
  assert.equal(h.xhrs.length, xhrsBefore);
});

test('an old cached position is ignored instead of pinning the forecast', () => {
  const geo = recordingGeo();
  const h = loadPkjs({geo});
  h.listeners.ready();
  const old = fix(40, -74, 10);
  old.timestamp = Date.now() - 3 * 3600 * 1000;
  geo.calls[0].ok(old);
  assert.equal(h.xhrs.length, 0);
  const now = fix(30, -97, 10);
  now.timestamp = Date.now();
  geo.calls[1].ok(now);
  assert.equal(new URL(h.xhrs[0].url).searchParams.get('latitude'), '30');
});

test('GPS failure with no cache falls back to HTTPS IP geolocation then weather', () => {
  const h = loadPkjs();
  h.listeners.ready();
  const ipUrl = new URL(h.xhrs[0].url);
  assert.equal(ipUrl.protocol, 'https:');
  assert.equal(ipUrl.hostname, 'get.geojs.io');
  h.xhrs[0].status = 200;
  h.xhrs[0].responseText = JSON.stringify({latitude: '30.2', longitude: '-97.7'});
  h.xhrs[0].onload();
  const wxUrl = new URL(h.xhrs[1].url);
  assert.equal(wxUrl.hostname, 'api.open-meteo.com');
  assert.equal(wxUrl.searchParams.get('latitude'), '30.2');
  assert.equal(wxUrl.searchParams.get('longitude'), '-97.7');
});

function recordingGeo() {
  const calls = [];
  return {
    calls,
    getCurrentPosition(ok, err, options) {
      calls.push({ok, err, options});
    },
  };
}

function fix(lat, lon, accuracy) {
  return {coords: {latitude: lat, longitude: lon, accuracy}};
}

test('hourly refresh updates the cached forecast and requests a new fix', () => {
  const cache = {lat: 30, lon: -97, updatedAt: 1, weather: {current: {temperature_2m: 70, weather_code: 0}}};
  let gpsCalls = 0;
  const h = loadPkjs({
    store: {wx2: JSON.stringify(cache)},
    geo: {
      getCurrentPosition() { gpsCalls += 1; },
    },
  });
  h.listeners.appmessage({payload: {CMD: 1}});
  assert.equal(gpsCalls, 1);
  assert.equal(h.xhrs.length, 1);
  assert.match(h.xhrs[0].url, /latitude=30/);
});

test('a cold start sends the network fix, then a tighter GPS fix if it moved', () => {
  const geo = recordingGeo();
  const h = loadPkjs({geo});
  h.listeners.ready();
  assert.equal(geo.calls.length, 1);
  assert.equal(geo.calls[0].options.enableHighAccuracy, false);
  assert.equal(geo.calls[0].options.maximumAge, 60000);
  geo.calls[0].ok(fix(30, -97, 4000));
  assert.equal(new URL(h.xhrs[0].url).searchParams.get('latitude'), '30');
  assert.equal(geo.calls.length, 2);
  assert.equal(geo.calls[1].options.enableHighAccuracy, true);
  assert.equal(geo.calls[1].options.maximumAge, 0);
  assert.equal(geo.calls[1].options.timeout, 20000);
  geo.calls[1].ok(fix(30.05, -97, 20));
  assert.equal(new URL(h.xhrs[1].url).searchParams.get('latitude'), '30.05');
});

test('a worse GPS reading does not replace a tighter network fix', () => {
  const geo = recordingGeo();
  const h = loadPkjs({geo});
  h.listeners.ready();
  geo.calls[0].ok(fix(30.2, -97.2, 40));
  geo.calls[1].ok(fix(31, -98, 5000));
  assert.equal(h.xhrs.length, 1);
  assert.equal(new URL(h.xhrs[0].url).searchParams.get('latitude'), '30.2');
});

test('a cached forecast waits for GPS instead of adopting a loose network fix', () => {
  const cache = {lat: 30, lon: -97, updatedAt: 1, weather: {current: {temperature_2m: 70, weather_code: 0}}};
  const geo = recordingGeo();
  const h = loadPkjs({store: {wx2: JSON.stringify(cache)}, geo});
  h.listeners.ready();
  assert.equal(h.xhrs.length, 1);
  geo.calls[0].ok(fix(30.05, -97, 5000));
  assert.equal(h.xhrs.length, 1);
  geo.calls[1].ok(fix(30.001, -97, 25));
  assert.equal(h.xhrs.length, 1);
});

test('GPS replaces the cached place once it moves about two kilometers', () => {
  const cache = {lat: 30, lon: -97, updatedAt: 1, weather: {current: {temperature_2m: 70, weather_code: 0}}};
  const geo = recordingGeo();
  const h = loadPkjs({store: {wx2: JSON.stringify(cache)}, geo});
  h.listeners.ready();
  geo.calls[0].ok(fix(30, -97, 4000));
  assert.equal(h.xhrs.length, 1);
  geo.calls[1].ok(fix(30.04, -97.04, 30));
  assert.equal(h.xhrs.length, 2);
  const url = new URL(h.xhrs[1].url);
  assert.equal(url.searchParams.get('latitude'), '30.04');
  assert.equal(url.searchParams.get('longitude'), '-97.04');
});

test('network and GPS failure with no cache falls back to IP geolocation', () => {
  const geo = recordingGeo();
  const h = loadPkjs({geo});
  h.listeners.ready();
  geo.calls[0].err({code: 1, message: 'denied'});
  geo.calls[1].err({code: 1, message: 'denied'});
  assert.equal(new URL(h.xhrs[0].url).hostname, 'get.geojs.io');
});

test('a hung location request falls back to IP geolocation', () => {
  const h = loadPkjs({geo: {getCurrentPosition() {}}});
  h.listeners.ready();
  assert.equal(h.xhrs.length, 0);
  h.timers.find((t) => t.delay === 27000).fn();
  assert.equal(new URL(h.xhrs[0].url).hostname, 'get.geojs.io');
});

test('a late GPS fix replaces an IP fallback', () => {
  const geo = recordingGeo();
  const h = loadPkjs({geo});
  h.listeners.ready();
  h.timers.find((t) => t.delay === 27000).fn();
  h.xhrs[0].status = 200;
  h.xhrs[0].responseText = JSON.stringify({latitude: '1', longitude: '2'});
  h.xhrs[0].onload();
  const before = h.xhrs.length;
  h.timers.find((t) => t.delay === 5000).fn();
  geo.calls[1].ok(fix(30, -97, 15));
  assert.equal(h.xhrs.length, before + 1);
  assert.equal(new URL(h.xhrs.at(-1).url).searchParams.get('latitude'), '30');
});

test('hourly refresh skips the fetch when a launch just refreshed the forecast', () => {
  const cache = {lat: 30, lon: -97, updatedAt: Date.now(), weather: {current: {temperature_2m: 70, weather_code: 0}}};
  const h = loadPkjs({store: {wx2: JSON.stringify(cache)}, geo: {getCurrentPosition() {}}});
  h.listeners.appmessage({payload: {CMD: 1}});
  assert.equal(h.xhrs.length, 0);
});

test('a second send waits until the first AppMessage settles', () => {
  const h = loadPkjs();
  vm.runInContext('sendToWatch("a"); sendToWatch("b")', h.context);
  assert.equal(h.sent.length, 1);
  assert.equal(h.sent[0].dict.PAYLOAD, 'a');
  h.sent[0].ok();
  assert.equal(h.sent.length, 2);
  assert.equal(h.sent[1].dict.PAYLOAD, 'b');
});

test('a nonsense fix timestamp does not throw the fix away', () => {
  const geo = recordingGeo();
  const h = loadPkjs({geo});
  h.listeners.ready();
  const odd = fix(30, -97, 1000);
  odd.timestamp = -640831233;
  geo.calls[0].ok(odd);
  assert.equal(new URL(h.xhrs[0].url).searchParams.get('latitude'), '30');
});

test('a failed forecast still sends the location so the watch can compute sunrise', () => {
  const h = loadPkjs();
  vm.runInContext('fetchWeather(30.2, -97.7)', h.context);
  h.xhrs[0].status = 503;
  h.xhrs[0].onload();
  assert.equal(h.sent[0].dict.PAYLOAD, '30.2,-97.7');
});

test('an error payload is a bare E', () => {
  const h = loadPkjs();
  vm.runInContext('fail("wx net")', h.context);
  assert.equal(h.sent[0].dict.PAYLOAD, 'E');
});

test('fail does not send an error after a forecast already landed', () => {
  const h = loadPkjs();
  vm.runInContext('sendToWatch({lat:30,lon:-97,weather:{current:{temperature_2m:70,weather_code:0}}})', h.context);
  h.sent[0].ok();
  vm.runInContext('fail("wx net")', h.context);
  assert.equal(h.sent.length, 1);
});

const CACHED = {lat: 30, lon: -97, updatedAt: 1, weather: {current: {temperature_2m: 70, weather_code: 0}}};

test('temperatures go to the watch in Fahrenheit by default', () => {
  const h = loadPkjs({store: {wx2: JSON.stringify(CACHED)}, geo: {getCurrentPosition() {}}});
  h.listeners.ready();
  assert.equal(payloadOf(h.sent[0])[3], '70');
});

test('choosing Celsius saves it and resends the cached forecast converted', () => {
  const h = loadPkjs({store: {wx2: JSON.stringify(CACHED)}});
  h.listeners.webviewclosed({response: encodeURIComponent(JSON.stringify({units: 'C'}))});
  assert.equal(JSON.parse(h.store.get('cfg1')).units, 'C');
  assert.equal(h.xhrs.length, 0, 'switching units needs no network');
  assert.equal(payloadOf(h.sent[0])[3], '21.1');
  h.sent[0].ok();
  h.listeners.webviewclosed({response: encodeURIComponent(JSON.stringify({units: 'F'}))});
  assert.equal(payloadOf(h.sent[1])[3], '70');
});

test('a cancelled or malformed settings page changes nothing', () => {
  const h = loadPkjs({store: {wx2: JSON.stringify(CACHED)}});
  for (const response of ['', 'CANCELLED', '%7B', encodeURIComponent('{"units":"K"}')])
    h.listeners.webviewclosed({response});
  h.listeners.webviewclosed(undefined);
  assert.equal(h.store.has('cfg1'), false);
  assert.equal(h.sent.length, 0);
});

test('the settings page opens with the current unit selected', () => {
  const h = loadPkjs({store: {cfg1: JSON.stringify({units: 'C'})}});
  h.listeners.showConfiguration();
  assert.match(h.opened[0], /^data:text\/html;charset=utf-8,/);
  const page = decodeURIComponent(h.opened[0].slice(h.opened[0].indexOf(',') + 1));
  assert.match(page, /value="C" checked/);
  assert.doesNotMatch(page, /value="F" checked/);
  assert.match(page, /pebblejs:\/\/close#/);
});

test('the theme rides along with every payload, classic by default', () => {
  const h = loadPkjs({store: {wx2: JSON.stringify(CACHED)}, geo: {getCurrentPosition() {}}});
  h.listeners.ready();
  assert.equal(h.sent[0].dict.THEME, 0);
});

test('choosing a theme saves it with the units and resends to the watch', () => {
  const h = loadPkjs({store: {wx2: JSON.stringify(CACHED)}});
  h.listeners.webviewclosed({response: encodeURIComponent(JSON.stringify({units: 'C', theme: 'white'}))});
  const saved = JSON.parse(h.store.get('cfg1'));
  assert.equal(saved.units, 'C');
  assert.equal(saved.theme, 'white');
  assert.equal(h.sent[0].dict.THEME, 2);
  h.sent[0].ok();
  h.listeners.showConfiguration();
  const page = decodeURIComponent(h.opened[0].slice(h.opened[0].indexOf(',') + 1));
  assert.match(page, /value="white" checked/);
  assert.doesNotMatch(page, /value="classic" checked/);
});

test('choosing Gray is on the settings page and sends theme 3', () => {
  const h = loadPkjs({store: {wx2: JSON.stringify(CACHED)}});
  h.listeners.showConfiguration();
  const page = decodeURIComponent(h.opened[0].slice(h.opened[0].indexOf(',') + 1));
  assert.match(page, /value="gray"/);
  assert.match(page, /> Gray</);
  h.listeners.webviewclosed({response: encodeURIComponent(JSON.stringify({units: 'F', theme: 'gray'}))});
  const saved = JSON.parse(h.store.get('cfg1'));
  assert.equal(saved.units, 'F');
  assert.equal(saved.theme, 'gray');
  assert.equal(h.sent[0].dict.THEME, 3);
});

test('choosing Black & gray is on the settings page and sends theme 4', () => {
  const h = loadPkjs({store: {wx2: JSON.stringify(CACHED)}});
  assert.equal(vm.runInContext('THEMES.join(",")', h.context), 'classic,black,white,gray,black-gray');
  h.listeners.showConfiguration();
  const page = decodeURIComponent(h.opened[0].slice(h.opened[0].indexOf(',') + 1));
  assert.match(page, /value="black-gray"/);
  assert.match(page, /> Black & gray</);
  h.listeners.webviewclosed({response: encodeURIComponent(JSON.stringify({units: 'F', theme: 'black-gray'}))});
  const saved = JSON.parse(h.store.get('cfg1'));
  assert.equal(saved.units, 'F');
  assert.equal(saved.theme, 'black-gray');
  assert.equal(h.sent[0].dict.THEME, 4);
});

test('a settings save without a theme keeps the saved one', () => {
  const h = loadPkjs({store: {wx2: JSON.stringify(CACHED), cfg1: JSON.stringify({units: 'F', theme: 'black'})}});
  h.listeners.webviewclosed({response: encodeURIComponent(JSON.stringify({units: 'C'}))});
  assert.equal(JSON.parse(h.store.get('cfg1')).theme, 'black');
  assert.equal(h.sent[0].dict.THEME, 1);
});

test('hourly refresh skips GPS when a tight network fix confirms the phone has not moved', () => {
  const cache = {lat: 30, lon: -97, updatedAt: 1, weather: {current: {temperature_2m: 70, weather_code: 0}}};
  const geo = recordingGeo();
  const h = loadPkjs({store: {wx2: JSON.stringify(cache)}, geo});
  h.listeners.appmessage({payload: {CMD: 1}});
  assert.equal(geo.calls.length, 1);
  assert.equal(geo.calls[0].options.enableHighAccuracy, false);
  geo.calls[0].ok(fix(30.001, -97.001, 200));
  assert.equal(geo.calls.length, 1, 'tight same-place network fix skips GPS');
  const gpsTimer = h.timers.find(t => t.delay === 5000);
  if (gpsTimer) gpsTimer.fn();
  assert.equal(geo.calls.length, 1, '5s fallback timer does not wake GPS either');
});

test('rapid relaunches within five minutes reuse the recent location check', () => {
  const geo = recordingGeo();
  const store = {wx2: JSON.stringify(freshCache())};
  const first = loadPkjs({store, geo});
  first.listeners.ready();
  assert.equal(geo.calls.length, 1);
  const second = loadPkjs({store: Object.fromEntries(first.store), geo});
  second.listeners.ready();
  assert.equal(second.sent.length, 1, 'still replays cached payload');
  assert.equal(geo.calls.length, 1, 'skips redundant geolocation check within 5 min');
});

test('failed AppMessage sends back off exponentially', () => {
  const h = loadPkjs();
  vm.runInContext('sendToWatch("a")', h.context);
  const delays = [];
  for (let i = 0; i < 5; i++) {
    h.sent.at(-1).err();
    const t = h.timers.at(-1);
    delays.push(t.delay);
    t.fn();
  }
  assert.deepEqual(delays, [2000, 4000, 8000, 16000, 32000]);
});

test('acked payload skips redundant BLE replay on relaunch, while CMD 2 forces replay', () => {
  const geo = recordingGeo();
  const store = {wx2: JSON.stringify(freshCache())};
  const first = loadPkjs({store, geo});
  first.listeners.ready();
  assert.equal(first.sent.length, 1);
  first.sent[0].ok();

  const second = loadPkjs({store: Object.fromEntries(first.store), geo});
  second.listeners.ready();
  assert.equal(second.sent.length, 0, 'skips redundant BLE cache replay after ACK');

  // Watch cold-booting without localStorage sends CMD 2 to request cache replay.
  second.listeners.appmessage({payload: {CMD: 2}});
  assert.equal(second.sent.length, 1, 'CMD 2 replays cached payload even when previously ACKed');
});

test('relaunch within 50 minutes skips weather refetch, while hourly CMD 1 still refreshes after 15 minutes', () => {
  const geo = recordingGeo();
  const thirtyMinOld = {lat: 30, lon: -97, updatedAt: Date.now() - 30 * 60 * 1000,
    weather: {current: {temperature_2m: 70, weather_code: 0}}};
  const h = loadPkjs({store: {wx2: JSON.stringify(thirtyMinOld)}, geo});
  h.listeners.ready();
  assert.equal(h.xhrs.length, 0, '30-min-old cache stays fresh across notification relaunch');
  h.listeners.appmessage({payload: {CMD: 1}});
  assert.equal(h.xhrs.length, 1, 'hourly CMD 1 refreshes cache older than 15 minutes');
});

test('coarse cell-tower jitter inside accuracy radius does not wake GPS or refetch', () => {
  const geo = recordingGeo();
  const h = loadPkjs({store: {wx2: JSON.stringify(freshCache())}, geo});
  h.listeners.ready();
  assert.equal(geo.calls.length, 1);
  // 0.025 deg (~2.8 km) away, but accuracy is +/-5000 m so cached place is inside the error circle.
  geo.calls[0].ok(fix(30.025, -97, 5000));
  assert.equal(geo.calls.length, 1, 'does not wake GPS on coarse cell jitter');
  assert.equal(h.xhrs.length, 0, 'does not move cached forecast on uncertain fix');
});

test('tight network fix in a new place skips GPS completely', () => {
  const geo = recordingGeo();
  const h = loadPkjs({store: {wx2: JSON.stringify(freshCache())}, geo});
  h.listeners.ready();
  geo.calls[0].ok(fix(30.3, -97, 50));
  assert.equal(geo.calls.length, 1, 'tight network fix needs no GPS');
  assert.equal(new URL(h.xhrs[0].url).searchParams.get('latitude'), '30.3');
});

test('move-check timer backs off to 30m when stationary or overnight and drops to 10m when moving', () => {
  const makeDate = (h) => class FakeDate extends Date {
    constructor(...args) { super(...(args.length ? args : [new Date(2026, 8, 9, h, 0, 0).getTime()])); }
    static now() { return new Date(2026, 8, 9, h, 0, 0).getTime(); }
  };
  const geo = recordingGeo();
  const dayDate = makeDate(14);
  const day = loadPkjs({store: {wx2: JSON.stringify({...freshCache(), updatedAt: dayDate.now()})}, geo, Date: dayDate});
  day.listeners.ready();
  assert.equal(day.timers.at(-1).delay, 20 * 60 * 1000, 'daytime base interval is 20m');
  geo.calls.at(-1).ok(fix(30.001, -97, 100)); // stillChecks = 1
  day.timers.at(-1).fn();
  geo.calls.at(-1).ok(fix(30.001, -97, 100)); // stillChecks = 2
  day.timers.at(-1).fn();
  assert.equal(day.timers.at(-1).delay, 30 * 60 * 1000, 'backs off to 30m once stationary');
  // Now move to a new place -> drops to 10m.
  geo.calls.at(-1).ok(fix(30.3, -97, 50));
  day.timers.at(-1).fn();
  assert.equal(day.timers.at(-1).delay, 10 * 60 * 1000, 'tracks every 10m while moving');

  const nightDate = makeDate(2);
  const night = loadPkjs({store: {wx2: JSON.stringify({...freshCache(), updatedAt: nightDate.now()})}, geo: recordingGeo(), Date: nightDate});
  night.listeners.ready();
  assert.equal(night.timers.at(-1).delay, 30 * 60 * 1000, 'overnight interval is 30m');
});

test('pkjs delivers a theme change made while an identical payload is already in flight', () => {
  const h = loadPkjs({store: {wx2: JSON.stringify(freshCache())}});
  h.listeners.ready();
  assert.equal(h.sent.length, 1);
  assert.equal(h.sent[0].dict.THEME, 0);
  h.listeners.webviewclosed({response: encodeURIComponent(JSON.stringify({units: 'F', theme: 'white'}))});
  assert.equal(h.sent.length, 1, 'waits for in-flight send');
  h.sent[0].ok();
  assert.equal(h.sent.length, 2, 'resends with updated theme once first settles');
  assert.equal(h.sent[1].dict.THEME, 2);
});

test('pkjs sends theme-only update when settings are saved offline before any forecast exists', () => {
  const h = loadPkjs();
  h.listeners.webviewclosed({response: encodeURIComponent(JSON.stringify({units: 'F', theme: 'black'}))});
  assert.equal(h.sent.length, 1);
  assert.deepEqual({...h.sent[0].dict}, {THEME: 1, FLAGS: 0});
});

test('pkjs samePlace wraps across the antimeridian', () => {
  const h = loadPkjs();
  assert.equal(vm.runInContext('samePlace(16.5, 179.995, 16.5, -179.995)', h.context), true);
  assert.equal(vm.runInContext('samePlace(16.5, 179.95, 16.5, -179.95)', h.context), false);
});

test('pkjs extracts merged hourly rain spans into the optional payload trailer', () => {
  const h = loadPkjs();
  vm.runInContext('fetchWeather(30, -97)', h.context);
  const xhr = h.xhrs[0];
  xhr.status = 200;
  const base = 1793404800; // 2026-10-31 00:00:00 UTC
  // Hourly slots are preceding-hour sums [t - 3600, t]:
  // - base + 3600: 0.1 mm @ 10% (dry noise)
  // - base + 7200 & base + 10800: 0.5 mm, 1.2 mm (one 2h shower: [base+3600, base+10800])
  // - base + 14400: 0.0 mm (1h dry gap -> stays separate!)
  // - base + 18000: 0.1 mm @ 50% (light drizzle -> wet: [base+14400, base+18000])
  const wx = {
    ...OPEN_METEO,
    hourly: {
      time: [base + 3600, base + 7200, base + 10800, base + 14400, base + 18000],
      precipitation: [0.1, 0.5, 1.2, 0.0, 0.1],
      precipitation_probability: [10, 80, 90, 20, 50],
    },
  };
  xhr.responseText = JSON.stringify(wx);
  xhr.onload();
  const raw = h.sent[0].dict.PAYLOAD;
  const [csv, rainPart] = raw.split(';');
  assert.ok(csv.startsWith('30,-97,'));
  assert.equal(rainPart, `${base + 3600}-${base + 10800},${base + 14400}-${base + 18000}`);
});

test('pkjs joins rain gaps <= 45 min and caps at 8 spans', () => {
  const h = loadPkjs();
  // 30-min sub-hourly slots with a 30-min dry gap join into one span.
  const joined = vm.runInContext(`extractRainSpans({
    time: [10000, 11800, 13600, 15400],
    precipitation: [0.5, 0.0, 0.4, 0.0],
    precipitation_probability: [80, 10, 80, 0]
  })`, h.context);
  assert.deepEqual(JSON.parse(JSON.stringify(joined)), [[6400, 13600]]);

  // 10 distinct 1h showers separated by 1h dry gaps collapse to 8 spans.
  const times = [];
  const precip = [];
  for (let i = 0; i < 20; i++) {
    times.push(100000 + i * 3600);
    precip.push(i % 2 === 0 ? 1.0 : 0.0);
  }
  const capped = vm.runInContext(`extractRainSpans(${JSON.stringify({time: times, precipitation: precip})})`, h.context);
  assert.equal(capped.length, 8);
});

test('pkjs packs display & alert toggles into FLAGS and resends when flags change', () => {
  const h = loadPkjs({store: {wx2: JSON.stringify(CACHED)}});
  h.listeners.webviewclosed({response: encodeURIComponent(JSON.stringify({
    units: 'F', theme: 'classic', battery: 'low', moon: false, rain: false, btVibe: true, btIcon: false,
  }))});
  // low=1 | hide_moon=4 | hide_rain=8 | bt_vibe=16 | hide_bt_icon=32 = 61
  assert.equal(h.sent[0].dict.FLAGS, 61);
  h.sent[0].ok();
  // Toggling everything back to default sends FLAGS: 0 even though THEME/PAYLOAD are unchanged.
  h.listeners.webviewclosed({response: encodeURIComponent(JSON.stringify({
    units: 'F', theme: 'classic', battery: 'always', moon: true, rain: true, btVibe: false, btIcon: true,
  }))});
  assert.equal(h.sent.length, 2);
  assert.equal(h.sent[1].dict.FLAGS, 0);
});

test('pkjs fixed location skips GPS and geocodes city names', () => {
  const geo = recordingGeo();
  const h = loadPkjs({geo});
  // Direct coordinates in settings
  h.listeners.webviewclosed({response: encodeURIComponent(JSON.stringify({
    units: 'F', theme: 'classic', locQuery: '35.68, 139.65',
  }))});
  assert.equal(geo.calls.length, 0, 'fixed coordinates skip GPS');
  assert.equal(h.xhrs.length, 1);
  assert.equal(new URL(h.xhrs[0].url).searchParams.get('latitude'), '35.68');
  assert.equal(new URL(h.xhrs[0].url).searchParams.get('longitude'), '139.65');

  // City name in settings triggers Open-Meteo geocoding then weather fetch
  h.listeners.webviewclosed({response: encodeURIComponent(JSON.stringify({
    units: 'F', theme: 'classic', locQuery: 'Reykjavik',
  }))});
  assert.equal(h.xhrs.length, 2);
  assert.equal(new URL(h.xhrs[1].url).hostname, 'geocoding-api.open-meteo.com');
  h.xhrs[1].status = 200;
  h.xhrs[1].responseText = JSON.stringify({
    results: [{name: 'Reykjavik', country_code: 'IS', latitude: 64.1466, longitude: -21.9426}],
  });
  h.xhrs[1].onload();
  assert.equal(h.xhrs.length, 3);
  assert.equal(new URL(h.xhrs[2].url).searchParams.get('latitude'), '64.1466');
  assert.equal(JSON.parse(h.store.get('cfg1')).loc.label, 'Reykjavik, IS');
});

test('pkjs rejects empty/null/out-of-range IP geolocation instead of teleporting to (0,0)', () => {
  for (const body of [
    JSON.stringify({latitude: '', longitude: ''}),
    JSON.stringify({latitude: null, longitude: null}),
    JSON.stringify({latitude: '95', longitude: '0'}),
    JSON.stringify({latitude: '0', longitude: '185'}),
  ]) {
    const h = loadPkjs();
    h.listeners.ready();
    h.xhrs[0].status = 200;
    h.xhrs[0].responseText = body;
    h.xhrs[0].onload();
    assert.equal(h.xhrs.length, 1, 'must not fetch weather for invalid IP coords');
    assert.equal(h.sent[0].dict.PAYLOAD, 'E');
  }
});

test('pkjs ignores corrupted localStorage cache and settings with null or out-of-range coords', () => {
  const h = loadPkjs({
    store: {
      wx2: JSON.stringify({lat: null, lon: null, updatedAt: Date.now(), weather: {current: {temperature_2m: 70, weather_code: 0}}}),
      cfg1: JSON.stringify({units: 'F', loc: {lat: null, lon: 0, label: 'bogus'}}),
    },
  });
  assert.equal(vm.runInContext('readCache()', h.context), null);
  assert.equal(vm.runInContext('readSettings().loc', h.context), null);
});

test('pkjs refuses malformed HTTP 200 Open-Meteo responses without poisoning cached weather', () => {
  const orig = JSON.stringify(freshCache());
  const h = loadPkjs({store: {wx2: orig}});
  vm.runInContext('fetchWeather(30, -97)', h.context);
  h.xhrs[0].status = 200;
  h.xhrs[0].responseText = JSON.stringify({error: true, reason: 'Daily API request limit exceeded'});
  h.xhrs[0].onload();
  assert.equal(h.store.get('wx2'), orig, 'error body must not overwrite valid cache');

  vm.runInContext('fetchWeather(30, -97)', h.context);
  h.xhrs[1].status = 200;
  h.xhrs[1].responseText = JSON.stringify({current: {temperature_2m: null, weather_code: null}});
  h.xhrs[1].onload();
  assert.equal(h.store.get('wx2'), orig, 'null weather fields must not overwrite valid cache');
});

test('pkjs clears stale AppMessage retry timer once a newer send succeeds', () => {
  const h = loadPkjs();
  vm.runInContext('sendToWatch("a")', h.context);
  h.sent[0].err();
  const retry = h.timers.at(-1);
  assert.equal(retry.delay, 2000);
  assert.equal(retry.cleared, false);
  // Before retry fires, a newer payload sends and succeeds.
  vm.runInContext('sendToWatch("b")', h.context);
  assert.equal(retry.cleared, true, 'old retry timer cancelled when newer send starts');
  h.sent[1].ok();
  assert.equal(h.sent.length, 2);
});

test('pkjs in-flight GPS fix cannot overwrite a newly configured fixed location', () => {
  const geo = recordingGeo();
  const h = loadPkjs({geo});
  h.listeners.ready();
  assert.equal(geo.calls.length, 1);
  // User sets fixed Tokyo coordinates while Auto GPS is still pending.
  h.listeners.webviewclosed({response: encodeURIComponent(JSON.stringify({
    units: 'F', theme: 'classic', locQuery: '35.68, 139.65',
  }))});
  assert.equal(h.xhrs.length, 1);
  assert.equal(new URL(h.xhrs[0].url).searchParams.get('latitude'), '35.68');
  // Now the old Auto GPS resolves with Austin -> must be ignored!
  geo.calls[0].ok(fix(30.26, -97.74, 15));
  assert.equal(h.xhrs.length, 1, 'stale GPS fix must not clobber fixed location');
});

test('pkjs geocode protects against stale responses and preserves concurrent settings edits', () => {
  const h = loadPkjs();
  // 1) User submits London, then immediately submits Tokyo before London returns.
  h.listeners.webviewclosed({response: encodeURIComponent(JSON.stringify({
    units: 'F', theme: 'classic', locQuery: 'London',
  }))});
  h.listeners.webviewclosed({response: encodeURIComponent(JSON.stringify({
    units: 'C', theme: 'black', locQuery: 'Tokyo',
  }))});
  assert.equal(h.xhrs.length, 2);
  // Tokyo resolves first:
  h.xhrs[1].status = 200;
  h.xhrs[1].responseText = JSON.stringify({results: [{name: 'Tokyo', country_code: 'JP', latitude: 35.68, longitude: 139.65}]});
  h.xhrs[1].onload();
  // Stale London resolves late -> must be ignored!
  h.xhrs[0].status = 200;
  h.xhrs[0].responseText = JSON.stringify({results: [{name: 'London', country_code: 'GB', latitude: 51.51, longitude: -0.13}]});
  h.xhrs[0].onload();
  const saved = JSON.parse(h.store.get('cfg1'));
  assert.equal(saved.loc.label, 'Tokyo, JP');
  assert.equal(saved.units, 'C');
  assert.equal(saved.theme, 'black');
  assert.equal(h.xhrs.length, 3, 'only Tokyo weather fetched');
  assert.equal(new URL(h.xhrs[2].url).searchParams.get('latitude'), '35.68');

  // 2) Concurrent settings edit (no locQuery) while geocode is in flight is preserved.
  const h2 = loadPkjs();
  h2.listeners.webviewclosed({response: encodeURIComponent(JSON.stringify({
    units: 'F', theme: 'classic', locQuery: 'Reykjavik',
  }))});
  h2.listeners.webviewclosed({response: encodeURIComponent(JSON.stringify({
    units: 'C', theme: 'white',
  }))});
  h2.xhrs[0].status = 200;
  h2.xhrs[0].responseText = JSON.stringify({results: [{name: 'Reykjavik', country_code: 'IS', latitude: 64.15, longitude: -21.94}]});
  h2.xhrs[0].onload();
  const saved2 = JSON.parse(h2.store.get('cfg1'));
  assert.equal(saved2.theme, 'white', 'concurrent theme edit preserved');
  assert.equal(saved2.units, 'C', 'concurrent unit edit preserved');
  assert.equal(saved2.loc.label, 'Reykjavik, IS');

  // 3) Clearing fixed location back to Auto cancels in-flight geocode and triggers GPS.
  const geo = recordingGeo();
  const h3 = loadPkjs({geo, store: {cfg1: JSON.stringify({units: 'F', theme: 'classic', loc: {lat: 35.68, lon: 139.65, label: 'Tokyo, JP'}})}});
  h3.listeners.webviewclosed({response: encodeURIComponent(JSON.stringify({
    units: 'F', theme: 'classic', locQuery: '',
  }))});
  assert.equal(JSON.parse(h3.store.get('cfg1')).loc, null);
  assert.equal(geo.calls.length, 1, 'clearing fixed location resumes GPS');
});

test('pkjs treats future clock-skew cache timestamps as stale and keeps worst-case payload under 512 B inbox', () => {
  const futureCache = {...freshCache(), updatedAt: Date.now() + 3600 * 1000};
  const h = loadPkjs({store: {wx2: JSON.stringify(futureCache)}, geo: {getCurrentPosition() {}}});
  h.listeners.ready();
  assert.equal(h.xhrs.length, 1, 'future updatedAt triggers refresh instead of staying fresh forever');

  // Worst-case wire payload: high-precision coords + 4 solar days + 8 rain spans.
  const worst = {
    lat: -33.8688197,
    lon: -151.2092955,
    updatedAt: 1793404800000,
    weather: {
      current: {temperature_2m: -12.4, weather_code: 99},
      utc_offset_seconds: -36000,
      daily: {
        time: [1793318400, 1793404800, 1793491200, 1793577600],
        sunrise: [1793340000, 1793426400, 1793512800, 1793599200],
        sunset: [1793383200, 1793469600, 1793556000, 1793642400],
      },
      rain: [
        [1793400000, 1793403600], [1793407200, 1793410800],
        [1793414400, 1793418000], [1793421600, 1793425200],
        [1793428800, 1793432400], [1793436000, 1793439600],
        [1793443200, 1793446800], [1793450400, 1793454000],
      ],
    },
  };
  const wire = vm.runInContext(`wirePayload(${JSON.stringify(worst)})`, h.context);
  // Pebble dict overhead for 3 keys (THEME int32, FLAGS int32, PAYLOAD cstring): 1 + 3*8 + 4 + 4 + len + 1.
  const dictBytes = 1 + 24 + 4 + 4 + Buffer.byteLength(wire, 'utf8') + 1;
  assert.ok(dictBytes < 460, `worst-case AppMessage (${dictBytes} B) fits comfortably inside 512 B inbox`);
});
