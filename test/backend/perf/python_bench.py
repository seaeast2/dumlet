"""Python implementation of the scalar kernels in the adjacent Dumlet files."""
import os
import sys
from time import perf_counter_ns


def integer(n):
    x, s = 157, 0
    for i in range(n):
        x = (x * 251 + 17 + i) & 65535
        s += x & 255
    return s + x


def motion(n):
    x, y, vx, vy = 19.625, 64.0, 0.3125, 0.75
    for _ in range(n):
        x += vx
        vy -= 0.03125
        y += vy
        if x < 0.0 or x > 256.0:
            vx = -vx
        if y < 0.0:
            y = -y
            vy = -vy
    return int(x * 65536.0) + int(y * 32.0)


def primes(n):
    s = 0
    for i in range(2, n + 1):
        d = 2
        while d * d <= i and i % d != 0:
            d += 1
        if d * d > i:
            s += i
    return s


def fib(n):
    if n < 2:
        return n
    return fib(n - 1) + fib(n - 2)


def array(n):
    a = [j * 13 for j in range(16)]
    x, s = 157, 0
    for i in range(n):
        idx = (x + i) & 15
        x = (a[idx] + x + 7) & 65535
        a[idx] = x
        s += x & 255
    return s + x


if __name__ == '__main__':
    functions = (integer, motion, primes, fib, array)
    calc = {f.__name__: f for f in functions}[sys.argv[1]]
    n, warm, count = map(int, sys.argv[2:])
    expected = int(os.environ['DUMLET_BENCH_EXPECT'])
    for i in range(-warm, count):
        start = perf_counter_ns()
        answer = calc(n)
        elapsed = perf_counter_ns() - start
        if answer != expected:
            raise ValueError((i, answer, expected))
        if i >= 0:
            print(elapsed, answer)
