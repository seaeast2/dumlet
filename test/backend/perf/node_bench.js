'use strict';

function integer(n) {
    let x = 157, s = 0;
    for (let i = 0; i < n; i++) {
        x = (x * 251 + 17 + i) & 65535;
        s += x & 255;
    }
    return s + x;
}

function motion(n) {
    let x = 19.625, y = 64, vx = 0.3125, vy = 0.75;
    for (let i = 0; i < n; i++) {
        x += vx;
        vy -= 0.03125;
        y += vy;
        if (x < 0 || x > 256) vx = -vx;
        if (y < 0) {
            y = -y;
            vy = -vy;
        }
    }
    return Math.trunc(x * 65536) + Math.trunc(y * 32);
}

function primes(n) {
    let s = 0;
    for (let i = 2; i <= n; i++) {
        let d = 2;
        while (d * d <= i && i % d !== 0) d++;
        if (d * d > i) s += i;
    }
    return s;
}

function fib(n) {
    if (n < 2) return n;
    return fib(n - 1) + fib(n - 2);
}

function array(n) {
    const a = new Int32Array(16);
    for (let j = 0; j < 16; j++) a[j] = j * 13;
    let x = 157, s = 0;
    for (let i = 0; i < n; i++) {
        const idx = (x + i) & 15;
        x = (a[idx] + x + 7) & 65535;
        a[idx] = x;
        s += x & 255;
    }
    return s + x;
}

const calc = {integer, motion, primes, fib, array}[process.argv[2]];
const [n, warm, count] = process.argv.slice(3).map(Number);
const expected = Number(process.env.DUMLET_BENCH_EXPECT);
const log = [];
for (let i = -warm; i < count; i++) {
    const start = process.hrtime.bigint();
    const answer = calc(n);
    const elapsed = process.hrtime.bigint() - start;
    if (answer !== expected) throw new Error('Sample ' + i + ' returned ' + answer);
    if (i >= 0) log.push(String(elapsed) + ' ' + answer);
}
console.log(log.join('\n'));
