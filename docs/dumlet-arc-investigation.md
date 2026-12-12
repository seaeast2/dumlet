# Dumlet 대입식과 ARC 조사

2026년 12월 12일 · 기준 커밋 `24d93ba` · [테스트 실행 방법](../test/backend/arc/README.md)

## 결론

`if ((item = next(i)) != null)`과 `for (i = 0; i < n; i += 1)`은 구현할 수 있다. 현재 파서는 ARC 설정을 읽기 전부터 해당 위치의 대입식을 거부한다. 문법을 허용한 실험에서 두 표현 모두 실행됐다. 다만 기존의 객체 대입, 임시 객체, 반복문 정리에 수명 오류가 있어 정식 지원 시 함께 고쳐야 한다. 이번 조사는 테스트용 실행 파일만 따로 만들었고 배포용 컴파일러와 VM을 변경하지 않았다.

### 지금 사용할 수 있는 형태

객체의 소유 변수를 루프 바깥에 두고 대입과 조건 검사를 분리한다. 반복마다 수집해야 한다면 이전 식의 평가가 모두 끝난 뒤 `clearmem()`을 호출한다. 아래 코드는 [실행한 예제](../test/backend/arc/flow/while_next.dum)의 핵심 부분이다.

```dum
Trace item = null;
int i = 0;
while (true) {
    item = next(i);
    clearmem();
    if (item == null) break;
    printf("V%d", item.id);
    i++;
}
```

[if 앞에서 대입](../test/backend/arc/flow/if_preassign.dum)과 [for 바깥 블록에서 객체 소유](../test/backend/arc/flow/for_preassign.dum)도 통과했다. 이 패턴이 모든 임시 객체와 배열의 해제를 보장하지는 않는다.

## 대입식 실험

[ParseExpr.cpp](../dumlet/frontend/ParseExpr.cpp#L68)의 `ParseExpression()`은 `ParseExpressionImpl(false)`를 호출한다. [ParseStmt.cpp](../dumlet/frontend/ParseStmt.cpp#L45)는 일반 문장에서는 `ParseExpressionOrAssignment()`를 쓰지만 조건과 `for`의 식 목록에서는 대입이 비활성인 경로를 쓴다. 괄호로 감싸도 같은 경로를 지난다. `for (int i = 0; ...; i++)`의 `int i = 0`은 선언으로 처리되며 [ForNode](../dumlet/Stmt.cpp#L646)가 초기화를 분리한다. `i++`는 후위 연산이다.

[타입 검사](../dumlet/TypeChecker.cpp#L815)에서는 조건이 `bool`이어야 한다. [코드 생성](../dumlet/backend/lowering/AstLowerer.cpp#L679)은 대입 후 저장한 값을 이미 반환한다. 따라서 조건을 사용할 때는 `if ((x = find()) != null)`처럼 명시적인 비교를 권장한다. `if (x = find())`에서 `x`가 객체면 대입식을 허용해도 타입 검사에서 거부된다. `if (Box x = ...)`처럼 조건에 변수를 선언하는 별도 문법은 이 실험 범위에 포함하지 않았다.

[18개 입력](../test/backend/arc/conditions.py)을 동일한 컴파일러에서 ARC를 끈 상태와 켠 상태로 각각 확인했다.

| 빌드 | 설정마다 관찰한 결과 |
| --- | --- |
| 기준 컴파일러 4개 구성 | 3개 실행 성공, 15개가 대입 연산자 위치에서 구문 오류 |
| 대입식을 허용한 x64 Debug 실험판 | 17개 실행 성공, 객체를 바로 조건으로 쓴 1개는 타입 오류 |
| 대입 순서도 조정한 x64 Debug 실험판 | 동일하게 17개 실행 성공, 1개 타입 오류 |

기준 컴파일러의 144회 검사에서 정상 입력은 출력까지 확인했다. 구문 오류는 `--parse-only`와 일반 컴파일의 오류 종류, 위치, 출력 파일 미생성까지 확인했다. 실험판은 각 36회 검사했다. 실험판은 가능성 확인을 위해 일반 표현식 전체에 대입을 열었다. 정식 문법에서는 허용 위치와 우선순위, 중첩 대입과 괄호 규칙을 명시하고 문법 문서와 진단 검사를 함께 바꿔야 한다.

## 자동 해제 검사

컴파일과 실행 모두 `-r`을 사용했다. x64와 Win32의 Debug·Release를 각각 기본 모드와 `--opt=2 --regalloc=linear`로 실행했다. 55개 샘플 × 8개 조합은 **440건 중 320건 통과, 120건 실패**다. 8개 조합에서 실패한 샘플 이름은 같았다. 15개는 재현 사례의 수이며 원인이 겹친다.

| 그룹 | 샘플 | 통과 | 실패 |
| --- | ---: | ---: | ---: |
| [기본 대입과 범위](../test/backend/arc/basics/) | 12 | 10 | 2 |
| [제어 흐름](../test/backend/arc/flow/) | 14 | 9 | 5 |
| [소유 관계와 배열](../test/backend/arc/owners/) | 14 | 12 | 2 |
| [함수와 클로저](../test/backend/arc/calls/) | 15 | 9 | 6 |

[힙 계수기](../test/backend/arc/probe.c)로 컴파일에 성공한 436건의 바이트코드를 별도 DVM에서 다시 실행했다. Debug의 4건은 클로저 컴파일 단계에서 제한 시간을 넘겨 힙 측정에서 제외했다. 각 Debug 조합에서 6개 사례에 7개 블록, 각 Release 조합에서 7개 사례에 8개 블록이 반납되지 않았다. 임시 객체를 사용한 별도 1개 사례에서는 모든 조합에서 중복 반납 요청을 검출했다. 나머지 실패 중에는 마지막에 메모리가 모두 반납돼도 중간에 참조 수가 잘못되거나 객체가 조기 소멸하는 경우가 있다.

[반복 회수](../test/backend/arc/basics/heap_reuse.dum)에서는 각 조합마다 1,024회 할당과 반납이 일치했고 동시에 사용한 블록은 최대 1개였다. [자기 대입](../test/backend/arc/basics/self_assign_single.dum), [공유 필드](../test/backend/arc/owners/shared_parents.dum), [재귀 전달](../test/backend/arc/calls/call_recursive.dum), [순환을 명시적으로 끊은 뒤의 해제](../test/backend/arc/owners/cycle_pair.dum)도 통과했다. 순환을 유지한 채 자동 수집되는지는 이 결과로 보장할 수 없다.

## 재현한 실패와 근거

| 재현 샘플 | 관찰과 해석 |
| --- | --- |
| [임시 인자](../test/backend/arc/calls/call_temporary_sibling.dum) | 첫 인자를 생성한 뒤 다음 인자가 `clearmem()`을 호출했다. 첫 객체의 소멸자가 두 번 실행됐고 힙 계수기는 같은 블록의 두 번째 반납을 중단했다. 호출이 인자를 인수할 때까지 앞선 임시 객체를 보호해야 한다. |
| [반환값 선택](../test/backend/arc/calls/call_return_choose.dum) | 두 로컬 중 반환한 객체가 호출자의 소유인데도 첫 수집에서 함께 소멸했다. [cv_incref](../dvm/dvm_ffi.c#L125)는 재취득한 객체가 큐의 맨 뒤일 때만 취소한다. 큐 중간의 항목과 빈 큐 검사를 함께 검토해야 한다. |
| [전역 변수 대입](../test/backend/arc/basics/rhs_reads_old.dum), [인자 재대입](../test/backend/arc/calls/call_parameter_reassign.dum), [수신 객체 재대입](../test/backend/arc/calls/call_receiver_reassign.dum) | 오른쪽 식 실행 중 기존 참조 수가 기대보다 1 작았다. 생성 IR에서 `decref`가 오른쪽 함수 호출보다 먼저 나왔다. 대입 순서만 조정한 실험에서 세 건 모두 정상화됐다. |
| [for 정상 종료](../test/backend/arc/flow/for_init_alias.dum), [본문 0회](../test/backend/arc/flow/for_zero_trip.dum) | 루프에서 선언한 객체가 종료 뒤에도 남았다. [루프 범위 처리](../dumlet/LocalResolver.cpp#L1291)에는 조건이 거짓인 출구에서 초기화 변수의 참조를 반납하는 동작이 없다. |
| [for continue](../test/backend/arc/flow/for_init_continue.dum), [while continue](../test/backend/arc/flow/while_continue_alias.dum), [switch break](../test/backend/arc/flow/switch_in_loop.dum) | `continue`가 루프 소유 변수까지 반납하고 `switch`의 `break`가 바깥 루프의 변수까지 반납했다. 반복 지역 변수의 이전 값이 슬롯에 남아 재대입할 때 다시 감소했고 참조 수 65,535도 관찰됐다. [범위 수집](../dumlet/Scope.cpp#L138)과 [분기별 정리](../dumlet/LocalResolver.cpp#L1225)가 실제 이동 대상과 일치해야 한다. |
| [객체 배열](../test/backend/arc/owners/array_element_cleanup.dum), [배열과 외부 별칭](../test/backend/arc/owners/array_surviving_alias.dum) | 배열만 반납되고 원소의 참조 수가 줄지 않았다. [배열 생성](../dumlet/backend/lowering/AstLowerer.cpp#L934)과 [삭제](../dumlet/backend/lowering/AstLowerer.cpp#L982) 사이에 참조 원소를 순회할 정보와 정리 경로가 필요하다. [원소 직접 교체](../test/backend/arc/owners/element_replacement.dum)는 정상이다. |
| [지역 변수 캡처](../test/backend/arc/calls/call_closure_local.dum) | 호출 결과는 맞았으나 캡처한 객체가 남았다. 생성 IR에서 클로저 생성자는 필드를 보유하고 소멸자는 해당 필드를 해제하지 않았다. |
| [this 캡처](../test/backend/arc/calls/call_closure_receiver.dum) | Debug 컴파일은 15초를 넘겼다. 동일한 오브젝트에 콘솔 진단을 연결하자 ARC 양쪽 모두 [ClosureResolver.cpp](../dumlet/ClosureResolver.cpp#L354)의 `invalid child` 단언이 확인됐다. `ReplaceChild`에 반환문 처리가 없다. Release도 ARC 양쪽에서 12 대신 x64는 108, Win32는 104를 출력했다. ARC 사용 시 1개 블록도 남았다. |
| [main 자연 종료](../test/backend/arc/basics/main_fallthrough.dum) | `void main()`이 명시적인 `return` 없이 끝나면 생성 IR에서 `clearmem`이 마지막 지역 변수의 `decref`보다 먼저 실행됐다. 소멸자가 호출되지 않고 한 블록이 남았다. |

## 권장 수정 순서

1. **표현식 수명과 대입 순서**를 고친다. 대입 대상은 한 번만 평가하고, 오른쪽 값을 평가한 뒤 새 값을 보유하고 저장한 다음 이전 값을 반납한다. 호출 인자와 반환값, 멤버와 배열의 수신 객체를 식이 끝날 때까지 보호한다. 수집 대기 중인 객체를 다시 보유하면 대기 상태를 취소하고 수집 시점에 소유 상태를 다시 검증한다.
2. **제어 흐름별 정리**를 도입한다. `continue`는 현재 반복에서 벗어나는 범위만, `break`는 실제 대상 루프나 `switch`에서 벗어나는 범위만 정리한다. `for` 초기화 변수는 정상 종료·`break`·`return`에서 정확히 한 번 반납한다. 재사용할 슬롯을 비우고 `main`의 모든 종료 경로에서 지역 변수 정리 후 수집한다.
3. **배열과 클로저**를 정리한다. 참조 원소 배열에 길이와 원소 구분 정보를 유지하고 채워진 슬롯마다 한 번씩 반납한다. 캡처 필드가 확정된 뒤 소멸자 정리를 생성한다. `this`를 캡처하는 반환문 변환을 ARC와 별도로 검증한다.
4. **대입식 문법**을 확정한다. `for` 초기식·증감식 및 괄호로 묶은 조건 대입식부터 허용하고 `bool` 조건 검사를 유지하는 안을 권장한다. [TypeEvaluator](../dumlet/TypeEvaluator.cpp#L81)의 오른쪽 타입과 [TypeChecker](../dumlet/TypeChecker.cpp#L128)의 저장 후 타입이 일치하도록 암시적 변환과 `null`도 검증한다.

파서만 바꾼 x64 Debug 실험의 수명 검사 결과는 40/55였다. 대입 순서까지 바꾼 실험에서는 43/55로 증가했다. 남은 12개를 해결하고 기존 문법 검사와 수명 검사를 함께 통과시키는 것을 정식 지원의 완료 조건으로 제안한다.
