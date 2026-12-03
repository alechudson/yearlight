const test = require('node:test');
const assert = require('node:assert/strict');
const {execFileSync} = require('node:child_process');
const path = require('node:path');
const os = require('node:os');
const fs = require('node:fs');

test('native C core (solar math, terminator scanlines, land cache, stars, CSV parser, moon)', () => {
	const root = path.join(__dirname, '..');
	const bin = path.join(os.tmpdir(), `yearlight-c-core-${process.pid}`);
	try {
		execFileSync('cc', [
			'-std=c99', '-Wall', '-Wextra', '-Werror', '-O2', '-DYL_HOST_TEST=1',
			path.join(root, 'src/c/yearlight_core.c'),
			path.join(root, 'tests/c_core.test.c'),
			'-lm', '-o', bin,
		], {stdio: 'pipe'});
		const out = execFileSync(bin, {encoding: 'utf8'});
		assert.match(out, /all C core assertions passed/);
	} finally {
		fs.rmSync(bin, {force: true});
	}
});
