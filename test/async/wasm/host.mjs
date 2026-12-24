import { readFileSync } from 'node:fs';
import assert from 'node:assert/strict';

const [binary,clock,scenario="ok"] = process.argv.slice(2);
const module = await WebAssembly.compile(readFileSync(binary));
for (const entry of WebAssembly.Module.imports(module)) {
    assert.equal(entry.module, 'env');
    assert.equal(entry.kind, 'function');
    assert(['dumlet_output', 'dumlet_trace'].includes(entry.name), entry.name);
}
assert.deepEqual(WebAssembly.Module.exports(module).map(e => e.name).sort(),
    ['dumlet_destroy','dumlet_error','dumlet_init','dumlet_post_event','dumlet_request','dumlet_tick','memory']);
const events = ['', 'create', 'resume', 'wait', 'finish'];
const create = async (active) => {
    let output = '';
    const {exports: api} = await WebAssembly.instantiate(module, {env: {
        dumlet_output: value => {output += value},
        dumlet_trace: (frame, ms, event, id, kind, pc) => {
            if (active) console.error([frame,ms,events[event],id >>> 0,kind,pc].join(' '));
        }
    }});
    assert.equal(api.dumlet_init(), 1);
    return {api, result: () => output};
};
const a = await create(true), b = await create(false);
assert.notEqual(a.api.memory, b.api.memory);
function error(api) {
    const offset = api.dumlet_error();
    const mem = new Uint8Array(api.memory.buffer);
    const end = mem.indexOf(0, offset);
    assert(offset > 0 && end >= offset);
    return new TextDecoder().decode(mem.slice(offset,end));
}
let status = 0;
if (scenario === "event") {
    for (const {api} of [a,b]) {
        assert.equal(api.dumlet_tick(0n,0n),0);
        const old = api.dumlet_request(42);
        assert(old);
        await Promise.reject(Error("host failure")).catch(() => {
            assert.equal(api.dumlet_post_event(old,0,0),-1);
        });
        assert.equal(api.dumlet_tick(1n,0n),-1);
        assert(error(api).includes("external operation failed"));
        api.dumlet_destroy();
        assert.equal(api.dumlet_post_event(old,1,999),0);
        assert.equal(api.dumlet_init(),1);
        assert.equal(api.dumlet_tick(0n,0n),0);
        assert.equal(api.dumlet_post_event(old,1,999),0);
        const token = api.dumlet_request(42);
        assert.equal(api.dumlet_post_event(token,1,123),1);
        assert.equal(api.dumlet_post_event(token,1,999),0);
        assert.equal(api.dumlet_tick(1n,1n<<40n),1);
    }
    status=1;
} else {
for (const line of readFileSync(clock,'utf8').trim().split('\n')) {
    const [frame,ms] = line.split(/\s+/).map(BigInt);
    status = a.api.dumlet_tick(frame,ms);
    assert.equal(b.api.dumlet_tick(frame,ms),status);
    assert.equal(a.result(),b.result());
    if (status) break;
}
}
if (scenario === "ok" || scenario === "event") assert.equal(status,1);
else {
    assert.equal(status,-1);
    assert(error(a.api).includes(scenario),error(a.api));
}
process.stdout.write(a.result());
for (const instance of [a,b]) {
    instance.api.dumlet_destroy();
    assert.equal(instance.api.dumlet_tick(0n,0n),-1);
}
