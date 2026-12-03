const test = require('node:test');
const assert = require('node:assert/strict');
const {execFileSync} = require('node:child_process');
const path = require('node:path');
const os = require('node:os');
const fs = require('node:fs');

test('native C core (1 px globe, 1:50m mask, terminator, land persist, moon, battery, stars, CSV)', () => {
	const root = path.join(__dirname, '..');
	const bin = path.join(os.tmpdir(), `yearlight-c-core-${process.pid}`);
	const moonFixture = JSON.parse(fs.readFileSync(path.join(root, 'tests/fixtures/moon.json'), 'utf8'));
	const moonInput = moonFixture.points.map((p) => `${p.t} ${p.lon} ${p.lat}`).join('\n') + '\n';
	try {
		execFileSync('cc', [
			'-std=c99', '-Wall', '-Wextra', '-Werror', '-O2', '-DYL_HOST_TEST=1',
			path.join(root, 'src/c/yearlight_core.c'),
			path.join(root, 'src/c/worldmask.c'),
			path.join(root, 'tests/c_core.test.c'),
			'-lm', '-o', bin,
		], {stdio: 'pipe'});
		const out = execFileSync(bin, {input: moonInput, encoding: 'utf8'});
		assert.match(out, /all C core assertions passed/);
	} finally {
		fs.rmSync(bin, {force: true});
	}
});
