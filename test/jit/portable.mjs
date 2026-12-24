// A single V8 module and instance, with a fresh Dumlet runtime per tick.
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {hrtime} from 'node:process';

const [file, warm, samples] = process.argv.slice(2);
const expected = Number(process.env.DUMLET_BENCH_EXPECT);
const mod = await WebAssembly.compile(readFileSync(file));
for (const item of WebAssembly.Module.imports(mod)) {
    assert.equal(item.module, 'env');
    assert.equal(item.kind, 'function');
    assert(['dumlet_trace', 'dumlet_output'].includes(item.name), item.name);
}
let answer, outputs;
const {exports: api} = await WebAssembly.instantiate(mod, {env: {
    dumlet_trace() {},
    dumlet_output(value) { answer = value; ++outputs; },
}});
const log = [];
for (let i = -Number(warm); i < Number(samples); ++i) {
    assert.equal(api.dumlet_init(), 1);
    outputs = 0;
    const start = hrtime.bigint();
    const status = api.dumlet_tick(0n, 0n);
    const ns = hrtime.bigint() - start;
    assert.equal(status, 1, 'expected completion in one tick');
    assert.equal(outputs, 1);
    assert.equal(answer, expected);
    api.dumlet_destroy();
    if (i >= 0) log.push(ns + ' ' + answer);
}
console.log(log.join('\n'));
