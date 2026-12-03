const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const vm = require('node:vm');
const path = require('node:path');
const wire = require('./wire.cjs');

function bootWatch(w = 200, h = 228, startIso = '2028-02-28T23:58:00Z') {
	let now = Date.parse(startIso);
	const begins = [];
	const texts = [];
	const rects = [];
	const events = {};
	class Clock extends Date {
		constructor(...args) { super(...(args.length ? args : [now])); }
		static now() { return now; }
	}
	class Poco {
		constructor() {
			this.Font = class { constructor(name, size) { this.name = name; this.size = size; } };
			this.width = w;
			this.height = h;
			this.unobstructed = {width: w, height: h};
		}
		makeColor(r, g, b) { return (r << 16) | (g << 8) | b; }
		begin(...args) { begins.push(args); }
		end() {}
		fillRectangle(color, x, y, rw, rh) { rects.push({color, x, y, width: rw, height: rh}); }
		drawText(text, font, color, x, y) {
			const last = texts[texts.length - 1];
			if (last && last.y === y && last.font === font && last.color === color && x === last.x + last.width + 1) {
				last.text += text;
				last.width = x + this.getTextWidth(text, font) - last.x;
				return;
			}
			texts.push({text, font, color, x, y, width: this.getTextWidth(text, font)});
		}
		getTextWidth(text, font) { return String(text).length * Math.ceil(font.size * 0.5); }
	}
	class Message { constructor() {} }
	const context = vm.createContext({
		Poco, Message, screen: {}, Date: Clock, console: {log() {}},
		watch: {hour12: false, addEventListener(name, fn) { events[name] = fn; }},
		setTimeout() {}, clearTimeout() {},
	});
	for (const file of ['worldmask', 'yearstars', 'main']) {
		const source = fs.readFileSync(path.join(__dirname, `../src/embeddedjs/${file}.js`), 'utf8')
			.replace(/^import .*;\r?\n/gm, '').replace(/^export /gm, '');
		vm.runInContext(source, context);
	}
	const evaluate = code => vm.runInContext(code, context);
	const reset = () => { begins.length = 0; texts.length = 0; rects.length = 0; };
	return {
		begins, texts, rects, events, eval: evaluate, reset,
		deliver(data) { reset(); context.payload = wire(data); evaluate('applyPayload(payload)'); },
		tick(ms) { reset(); now = ms; events.minutechange({date: new Clock()}); },
		textList() { return texts.map(t => t.text); },
	};
}

function loadPkjs(options = {}) {
	const store = new Map(Object.entries(options.store || {}));
	const sent = [];
	const timers = [];
	const listeners = {};
	class XMLHttpRequest { open() {} send() {} }
	const localStorage = {
		getItem(k) { return store.has(k) ? store.get(k) : null; },
		setItem(k, v) { store.set(k, String(v)); },
	};
	const context = vm.createContext({
		XMLHttpRequest, localStorage,
		Pebble: {
			addEventListener(name, fn) { listeners[name] = fn; },
			sendAppMessage(dict, ok, err) { sent.push({dict, ok, err}); },
			openURL() {},
		},
		navigator: {geolocation: options.geo},
		console: {log() {}},
		setTimeout(fn, delay) { timers.push({fn, delay}); return timers.length; },
		Date, JSON, Math, isFinite,
	});
	vm.runInContext(fs.readFileSync(path.join(__dirname, '../src/pkjs/index.js'), 'utf8'), context);
	return {context, sent, timers, listeners, store};
}

test('leap-year midnight rollover updates date, lit star count, and triggers globe redraw', () => {
	// Use local timestamps so getDate()/getMonth() cross Feb 28 -> Feb 29 -> Mar 1 cleanly.
	const feb28 = new Date(2028, 1, 28, 23, 59, 0).getTime();
	const feb29 = new Date(2028, 1, 29, 0, 0, 0).getTime();
	const mar01 = new Date(2028, 2, 1, 0, 0, 0).getTime();
	const h = bootWatch(200, 228, new Date(feb28).toISOString());
	h.deliver({lat: 30, lon: -97, updatedAt: feb28, weather: {current: {temperature_2m: 70, weather_code: 0}, utc_offset_seconds: 0}});
	assert.ok(h.textList().includes('MON FEB 28'));
	assert.equal(h.eval('globeDrawn.stars'), 59);

	h.tick(feb29);
	assert.deepEqual(h.begins[0], [], 'new star count triggers full globe redraw');
	assert.ok(h.textList().includes('TUE FEB 29'));
	assert.equal(h.eval('globeDrawn.stars'), 60);

	h.tick(mar01);
	assert.ok(h.textList().includes('WED MAR 1'));
	assert.equal(h.eval('globeDrawn.stars'), 61);
});

test('multi-day offline run transitions cleanly from forecast solar days to computed solar days and recovers', () => {
	const start = Date.UTC(2026, 8, 9, 12, 0);
	const sec = Date.UTC(2026, 8, 9) / 1000;
	const h = bootWatch(200, 228, new Date(start).toISOString());
	h.deliver({lat: 30.3, lon: -97.7, updatedAt: start, weather: {
		current: {temperature_2m: 80, weather_code: 0}, utc_offset_seconds: -18000,
		daily: {
			time: [sec + 18000, sec + 104400],
			sunrise: [sec + 43200, sec + 129600],
			sunset: [sec + 86400, sec + 172800],
		},
	}});
	assert.equal(h.eval('state.status'), 'ready');

	// Jump 3 days ahead (past forecast expiry, > 2h stale) and step across sunrise & sunset.
	for (const hOffset of [72, 78, 84, 90, 96]) {
		h.tick(start + hOffset * 3600000);
		assert.equal(h.eval('state.status'), 'stale');
		const phase = h.eval('solarPhaseFor(new Date())');
		assert.ok(phase && phase.start < phase.end, `computed phase valid at +${hOffset}h`);
	}

	// Fresh forecast arrives: status returns to ready and phaseCache refreshes.
	const recoveredAt = start + 96 * 3600000;
	h.deliver({lat: 30.3, lon: -97.7, updatedAt: recoveredAt, weather: {
		current: {temperature_2m: 74, weather_code: 3}, utc_offset_seconds: -18000,
	}});
	assert.equal(h.eval('state.status'), 'ready');
	assert.ok(h.textList().includes('74°'));
});

test('toggling 12/24h updates both clock and cached solar endpoint labels immediately', () => {
	const t = Date.UTC(2026, 8, 9, 18, 0);
	const sec = Date.UTC(2026, 8, 9) / 1000;
	const h = bootWatch(260, 260, new Date(t).toISOString());
	h.deliver({lat: 30, lon: -97, updatedAt: t, weather: {
		current: {temperature_2m: 82, weather_code: 0}, utc_offset_seconds: -18000,
		daily: {time: [sec + 18000], sunrise: [sec + 43200], sunset: [sec + 86400]},
	}});
	assert.ok(h.textList().includes('RISE 07:00'));
	h.eval('watch.hour12 = true');
	h.tick(t + 60000);
	assert.deepEqual(h.begins, [[0, 150, 260, 110]], 'hour12 toggle forces full HUD redraw');
	assert.ok(h.textList().includes('RISE 7:00a'));
	assert.ok(h.textList().includes('SET 7:00p'));
});

test('pkjs delivers a theme change made while an identical payload is already in flight', () => {
	const cache = {lat: 30, lon: -97, updatedAt: Date.now(), weather: {current: {temperature_2m: 70, weather_code: 0}}};
	const h = loadPkjs({store: {wx2: JSON.stringify(cache)}});
	h.listeners.ready();
	assert.equal(h.sent.length, 1);
	assert.equal(h.sent[0].dict.THEME, 0);
	// User saves a new theme while the first AppMessage is still in flight.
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
	assert.deepEqual({...h.sent[0].dict}, {THEME: 1});
});

test('pkjs samePlace wraps across the antimeridian', () => {
	const h = loadPkjs();
	assert.equal(vm.runInContext('samePlace(16.5, 179.995, 16.5, -179.995)', h.context), true);
	assert.equal(vm.runInContext('samePlace(16.5, 179.95, 16.5, -179.95)', h.context), false);
});
