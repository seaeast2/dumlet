# Tidal Halo

고리 행성과 오로라가 호수에 비치는 Vulkan 예제입니다. [tidal_halo.dum](tidal_halo.dum)이 배경, 천체, 유성, 숲, 수면과 최종 픽셀 색을 계산합니다. 별도 이미지나 텍스처 파일은 필요 없습니다.

## 실행

Linux에서는 저장소 루트에서 실행합니다. C11 컴파일러, X11 개발 헤더, Vulkan 1.2를 지원하는 장치와 드라이버, Vulkan 헤더, `glslangValidator`, `spirv-val`이 필요합니다. [기본 빌드](../../README.md#빌드와-실행)에 필요한 RapidJSON이 기본 경로에 없으면 `RAPIDJSON_INCLUDE`를 지정하세요. 실행 스크립트는 `out/async-tools/sysroot/usr`도 살펴봅니다.

```bash
./samples/spirv/run.sh
./samples/spirv/run.sh --size 960 540 --palette 2
./samples/spirv/run.sh --check
```

외장 GPU와 Intel 내장 GPU가 함께 있으면 뷰어는 기본적으로 외장 GPU를 우선합니다. Linux에서 아래 파일이 있는 경우 이 명령으로 해당 실행에만 Intel Vulkan 드라이버를 지정할 수 있습니다. 실행 로그 첫 줄의 장치 이름을 확인하세요.

```bash
VK_DRIVER_FILES=/usr/share/vulkan/icd.d/intel_icd.json ./samples/spirv/run.sh
```

Windows용 [run.cmd](run.cmd)는 Visual Studio 2022의 x64 Native Tools 명령 프롬프트와 Vulkan SDK를 전제로 합니다. 먼저 솔루션을 Debug x64로 빌드하고 `samples\spirv\run.cmd`를 실행하세요. Windows 실행은 검증하지 않았습니다. 외부 도구 경로와 임시 디렉터리에 공백이 없는 환경을 권장합니다.

| 조작 | 동작 |
|---|---|
| 마우스 이동 | 행성과 전경의 시차 조절 |
| 1 / 2 / 3 | 보랏빛 황혼 / 호박빛 노을 / 청록빛 극광 |
| Space | 정지·재생 |
| Esc 또는 Q | 종료 |

## 프레임 처리

`@computeFrames async Task draw`의 호출 하나가 픽셀 하나를 맡습니다. `await nextFrame()`에서 유성의 잔광과 직전 시각을 포함한 상태를 저장합니다. 다음 프레임 번호가 들어오면 해당 위치에서 실행을 이어갑니다. 이 예제는 1280×720에서 921,600개의 호출을 64개씩 묶어 14,400개 작업 그룹으로 실행합니다.

[viewer.c](viewer.c)는 입력 버퍼에 너비·높이·경과 밀리초·팔레트·마우스 좌표를 전달합니다. 셰이더의 색상 출력은 BGRx 형식입니다. 상태 버퍼 크기는 컴파일러가 만든 `tidal_halo.layout.json`의 `stateWords`에서 읽습니다. 첫 제출 때만 상태를 초기화하고 프레임 사이에 메모리 장벽을 설정합니다. 호스트는 fence를 확인한 뒤 GPU가 완성한 픽셀을 X11 또는 Win32 창에 표시합니다.

`--check`는 창을 띄우지 않고 시간에 따른 출력 변화, 동일 프레임의 중복 실행 방지, 세 가지 색상과 시차를 확인합니다. 기본 출력 경로는 `out/halo`입니다. `--raw N`은 초당 30프레임의 가상 시계로 N장을 표준 출력에 순서대로 씁니다. `--ms`로 시작 시각을 지정할 수 있습니다.

GStreamer가 설치된 Linux에서 10초 분량을 저장하려면 아래 명령을 사용하세요.

```bash
./samples/spirv/run.sh --raw 300 | gst-launch-1.0 -q fdsrc ! \
  rawvideoparse format=bgrx width=1280 height=720 framerate=30/1 ! \
  videoconvert ! video/x-raw,format=I420 ! \
  vp9enc threads=6 cpu-used=4 deadline=1 target-bitrate=7500000 ! \
  webmmux ! filesink location=tidal_halo.webm
```
