"""Run Tidal Halo SPIR-V on Intel and NVIDIA, separate from the CPU JIT score.

Linux x86-64, with access to the GPUs and the corresponding Vulkan ICDs.
python3 test/jit/gpu.py --bin out --out out/jit/gpu
"""
import argparse
import csv
from datetime import datetime
from hashlib import sha256
import json
import math
import os
from pathlib import Path
import platform
import re
import statistics
import subprocess

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
SAMPLE = ROOT / 'samples/spirv'
ICD_DIR = Path('/usr/share/vulkan/icd.d')


def digest(path):
    return sha256(path.read_bytes()).hexdigest()


def execute(out, name, env, *cmd):
    with (out / 'commands.jsonl').open('a') as log:
        print(json.dumps(dict(argv=list(map(str, cmd)), driver=env.get('VK_DRIVER_FILES'))), file=log)
    with (out / (name+'.log')).open('w') as err, (out / (name+'.csv')).open('w') as stdout:
        subprocess.run(cmd, cwd=ROOT, env=env, check=True, timeout=300, stdout=stdout, stderr=err)


def times(values):
    ordered = sorted(values)
    if not ordered or ordered[0] <= 0 or not math.isfinite(ordered[-1]):
        raise ValueError('Invalid timing sample')
    return dict(mean=statistics.fmean(ordered), median=statistics.median(ordered),
                p95=ordered[math.ceil(.95 * len(ordered))-1], maximum=ordered[-1])


def measure(opts, env, backend, stride):
    path = ICD_DIR / (backend + '_icd.json')
    device_env = dict(env, VK_DRIVER_FILES=str(path), VK_ICD_FILENAMES=str(path))
    execute(opts.out, backend, device_env, opts.out / 'gpu', opts.out / 'tidal_halo.spv',
            backend, str(stride), str(opts.warmup), str(opts.frames))
    log = (opts.out / (backend+'.log')).read_text()
    info = dict(re.findall(r'^(\w+)=(.+)$', log, re.M))
    check = re.search(r'Animation, repeated frame, palettes and parallax passed \[(.+?)\]', log)
    if not check or '1280x720' not in log:
        raise ValueError(f'Missing {backend} correctness evidence')
    csv_file = opts.out / (backend+'.csv')
    rows = list(csv.DictReader(csv_file.read_text().splitlines()))
    if [int(r['frame']) for r in rows] != list(range(opts.warmup, opts.warmup + opts.frames)):
        raise ValueError(f'Incomplete frame sequence for {backend}')
    period = float(info['period_ns'])
    host = [int(r['render_ns']) for r in rows]
    ticks = [int(r['gpu_ticks']) for r in rows]
    elapsed = int(info['elapsed_ns'])
    if sum(host) > elapsed:
        raise ValueError('Invalid host elapsed time')
    results = dict(device=info, icd=path.name, checks=check[1].split(), fps=opts.frames*1e9/elapsed,
                   host_ms=times(v/1e6 for v in host), gpu_ms=times(t*period/1e6 for t in ticks),
                   host_ns=host, gpu_ticks=ticks, csv_sha256=digest(csv_file))
    print(f"{info['device']}  {results['fps']:.2f} FPS  "
          f"GPU {results['gpu_ms']['median']:.3f} ms  host {results['host_ms']['median']:.3f} ms", flush=True)
    return results


def extras(opts, rows):
    notes = [f'Tidal Halo는 1280×720에서 화면 출력과 대기 없이 {opts.warmup}프레임을 예열하고 '
             f'{opts.frames:,}프레임을 측정했습니다. 시뮬레이션 시각은 매 프레임 20 ms씩 전진합니다. '
             'GPU 시간은 Vulkan 디스패치 앞뒤의 타임스탬프 차이입니다. 호스트 시간에는 명령 제출과 펜스 대기가 포함됩니다. '
             '처리량은 측정 프레임 수를 타임스탬프 조회까지 포함한 총 경과 시간으로 나눈 값입니다.']
    checks, metrics = [], []
    for row in rows.values():
        device = row['device']
        name = device['device']
        host, gpu = row['host_ms'], row['gpu_ms']
        checks.append(dict(name='SPIR-V · ' + name, status='pass',
                           detail='애니메이션, 동일 프레임 재호출, 팔레트 전환, 시차 검사 통과 · ' + device['driver']))
        metrics.append(dict(name=name, metric='Vulkan · Tidal Halo',
                            value=f"{row['fps']:.2f} FPS · GPU 중앙값 {gpu['median']:.3f} ms · GPU P95 {gpu['p95']:.3f} ms",
                            detail=f"호스트 중앙값 {host['median']:.3f} ms · P95 {host['p95']:.3f} ms"))
    return {'async': metrics, 'checks': checks, 'notes': notes}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--bin', type=Path, default=ROOT / 'out')
    parser.add_argument('--out', type=Path, required=True)
    parser.add_argument('--driver', choices=['intel', 'nvidia'], action='append')
    parser.add_argument('--warmup', type=int, default=100)
    parser.add_argument('--frames', type=int, default=1000)
    opts = parser.parse_args()
    opts.driver = opts.driver or ['intel', 'nvidia']
    if len(set(opts.driver)) != len(opts.driver) or not all(1 <= v <= 10000 for v in (opts.frames, opts.warmup)):
        parser.error('Use distinct drivers and counts in [1, 10000]')
    opts.out = opts.out.resolve()
    opts.out.mkdir(parents=True, exist_ok=False)
    compiler = opts.bin.resolve() / 'dumletc'
    sdk = ROOT / 'out/async-tools/sysroot/usr'
    env = os.environ.copy()
    if sdk.is_dir():
        for key, folder in (('PATH', 'bin'), ('LD_LIBRARY_PATH', 'lib/x86_64-linux-gnu'),
                            ('VK_LAYER_PATH', 'share/vulkan/explicit_layer.d')):
            env[key] = os.pathsep.join(filter(None, (str(sdk / folder), env.get(key))))
    source = SAMPLE / 'tidal_halo.dum'
    spv = opts.out / 'tidal_halo.spv'
    layout = opts.out / 'tidal_halo.layout.json'
    execute(opts.out, 'compiler', env, compiler, '--backend=spirv', '--verify-ir', '-o', spv, source)
    execute(opts.out, 'validate', env, 'spirv-val', '--target-env', 'vulkan1.2', spv)
    execute(opts.out, 'host', env, 'cc', '-std=c11', '-O2', '-Wall', '-Wextra', '-I'+str(sdk / 'include'),
            HERE / 'gpu.c', '-o', opts.out / 'gpu', '-l:libvulkan.so.1', '-lX11')
    settings = json.loads(layout.read_text())
    if settings['bindings'] != [0, 1, 2] or settings['localSize'] != 64 or settings['pushBytes'] != 12:
        raise ValueError('Unexpected computeFrames layout')
    files = [Path(__file__), HERE / 'gpu.c', SAMPLE / 'viewer.c', compiler, source, spv, layout, opts.out / 'gpu']
    metadata = dict(date=datetime.now().astimezone().isoformat(), platform=platform.platform(),
                    warmup=opts.warmup, frames=opts.frames, size=[1280, 720], timestep_ms=20, layout=settings,
                    sha256={p.name: digest(p) for p in files})
    rows = {d: measure(opts, env, d, settings['stateWords']) for d in opts.driver}
    for filename, data in [('results.json', dict(metadata=metadata, results=rows)), ('extras.json', extras(opts, rows))]:
        (opts.out / filename).write_text(json.dumps(data, indent=2, ensure_ascii=False, allow_nan=False)+'\n')


if __name__ == '__main__':
    main()
