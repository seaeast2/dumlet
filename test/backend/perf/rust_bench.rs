use std::{env, hint::black_box, time::Instant};
fn integer(n: i32) -> i32 {
    let (mut x, mut s) = (157, 0);
    for i in 0..n {
        x = (x * 251 + 17 + i) & 65535;
        s += x & 255;
    }
    s + x
}
fn motion(n: i32) -> i32 {
    let (mut x, mut y, mut vx, mut vy) = (19.625_f32, 64.0_f32, 0.3125_f32, 0.75_f32);
    for _ in 0..n {
        x += vx;
        vy -= 0.03125;
        y += vy;
        if x < 0.0 || x > 256.0 {
            vx = -vx;
        }
        if y < 0.0 {
            y = -y;
            vy = -vy;
        }
    }
    (x * 65536.0) as i32 + (y * 32.0) as i32
}
fn primes(n: i32) -> i32 {
    let mut s = 0;
    for i in 2..=n {
        let mut d = 2;
        while d * d <= i && i % d != 0 {
            d += 1;
        }
        if d * d > i {
            s += i;
        }
    }
    s
}
fn fib(n: i32) -> i32 {
    if n < 2 {
        return n;
    }
    fib(n - 1) + fib(n - 2)
}
fn array(n: i32) -> i32 {
    let mut a = vec![0_i32; 16];
    for j in 0..16 {
        a[j] = j as i32 * 13;
    }
    let (mut x, mut s) = (157, 0);
    for i in 0..n {
        let idx = ((x + i) & 15) as usize;
        x = (a[idx] + x + 7) & 65535;
        a[idx] = x;
        s += x & 255;
    }
    s + x
}
fn main() {
    let args: Vec<String> = env::args().collect();
    let calc: fn(i32) -> i32 = match args[1].as_str() {
        "integer" => integer,
        "motion" => motion,
        "primes" => primes,
        "fib" => fib,
        "array" => array,
        _ => panic!(),
    };
    let n: i32 = args[2].parse().unwrap();
    let warm: i32 = args[3].parse().unwrap();
    let count: i32 = args[4].parse().unwrap();
    let expected: i32 = env::var("DUMLET_BENCH_EXPECT").unwrap().parse().unwrap();
    for i in -warm..count {
        let start = Instant::now();
        let answer = black_box(calc(black_box(n)));
        let elapsed = start.elapsed().as_nanos();
        assert_eq!(answer, expected);
        if i >= 0 {
            println!("{} {}", elapsed, answer);
        }
    }
}
