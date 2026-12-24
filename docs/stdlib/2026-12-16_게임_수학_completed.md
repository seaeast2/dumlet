# 게임 수학

[시작하기](2026-12-16_Dumlet_표준_라이브러리_1.0_사용_안내_completed.md) · [스칼라 예제](../../test/stdlib/math/scalars.dum) · [이동과 충돌 예제](../../test/stdlib/math/motion.dum)

## Math

`import Math;`로 전역 함수를 불러온다. `Min(a, b)`, `Max(a, b)`, `Clamp(value, low, high)`는 모든 인자가 `int`이거나 모두 `float`인 두 경우를 지원하고 같은 타입을 반환한다. `Clamp`는 양 끝을 포함한다. `low <= high`인 범위를 전달한다.

`float Lerp(float a, float b, float t)`는 `a + (b - a) * t`를 계산한다. `t`는 제한하지 않는다. `Lerp(2.0f, 6.0f, 0.25f)`는 3이고 `t`가 1.5이면 8이다.

## Vector2와 Vector3

`new Vector2(x, y)`와 `new Vector3(x, y, z)`의 좌표는 `float`다. 각 모듈은 다음 메서드를 제공한다.

| 호출 | 결과 |
| --- | --- |
| `v.Add(w)`, `v.Subtract(w)` | 같은 차원 벡터의 성분별 합과 차 |
| `v.Scale(factor)` | 모든 성분에 실수 하나를 곱한 벡터 |
| `v.Dot(w)` | 내적을 나타내는 실수 |
| `v.LengthSquared()` | 길이의 제곱을 나타내는 실수 |

앞의 세 연산은 원본을 유지하고 매번 새 객체를 반환한다. 수동 관리 모드에서는 중간 결과까지 `local`로 받거나 사용 후 직접 해제한다. ARC는 반환값의 마지막 참조를 놓으면 수거한다. 벡터 생성과 소멸에는 출력이 없다.

## Rect와 Color

`new Rect(x, y, width, height)`는 좌상단과 크기 네 값을 실수로 받는다. `Contains(Vector2 p)`는 좌·상단을 포함하고 우·하단을 제외한다. `Intersects(Rect other)`는 겹치는 면적이 양수일 때만 참이다. 크기가 0 이하인 축이 있으면 빈 사각형으로 본다.

`new Color(r, g, b, a)`와 `Set(r, g, b, a)`는 각 정수를 0부터 255까지로 제한한다. 필드에 직접 쓰면 보정되지 않으므로 변경할 때는 `Set`을 쓴다.

```dum
local Vector2 velocity = new Vector2(3.0f, 4.0f);
local Vector2 pos = velocity.Scale(2.0f);
local Rect target = new Rect(6.0f, 8.0f, 4.0f, 2.0f);
local Color tint = new Color(0, 0, 0, 255);
if (target.Contains(pos)) tint.Set(300, -1, 5, 128);
```

위 예제의 이동 결과는 `(6, 8)`이다. 좌상단에 닿으므로 색은 `(255, 0, 5, 128)`로 바뀐다.
