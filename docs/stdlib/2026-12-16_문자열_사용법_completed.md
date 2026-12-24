# 문자열 사용법

간단한 연결에는 기본 타입 `string`의 `+`와 `+=`를 쓴다. 여러 번 반복해서 붙일 때는 [StringBuilder](../../stdlib/text/StringBuilder.dum)를 사용하면 앞부분을 매번 복사하는 비용을 줄일 수 있다. [측정 결과](../2026-12-16_Dumlet_String_1.0_검증_결과_completed.md#반복-연결-측정)에서 1,000회까지는 `+=`의 전체 실행 시간 중앙값이 더 짧았다. 빌더의 장점은 반복할 때 할당과 복사량이 줄어든다는 점이다.

## 연결과 값 비교

기본 연산은 모듈을 가져오지 않아도 된다. [인사 예제](../../test/string/core/greet.dum)를 저장소 루트에서 실행한다.

```powershell
.\x64Debug\dl.exe test/string/core/greet.dum -o greeting
.\x64Debug\dvm.exe greeting.vm
```

```dum
void printf(string fmt, string value);

string greet(string name) {
    return "Hello, " + name;
}

int main() {
    string message = greet("Dumlet");
    string original = message;
    message += "!";
    printf("%s | ", original);
    printf("%s", message);
    return 0;
}
```

출력은 `Hello, Dumlet | Hello, Dumlet!`이다. `message += "!"`는 새 값을 만들어 `message`만 갱신한다. `original`은 계속 이전 값을 가리킨다. `==`와 `!=`는 대소문자를 구별해 내용을 비교한다. 유니코드 정규화는 하지 않는다.

- `1 + 2 + "점"`은 `"3점"`, `"점수" + 1 + 2`는 `"점수12"`다. `"점수" + (1 + 2)`로 묶으면 `"점수3"`이 된다.
- `string score = ToString(42);`처럼 변환을 명시한다. 연결할 때는 `int`, `float`, `bool`을 자동으로 변환한다. 논리값은 `true`와 `false`, 실수는 소수점 `.`을 사용하며 지수 표기가 나올 수 있다. 음의 0과 특수값의 표기는 `-0`, `Infinity`, `-Infinity`, `NaN`이다.
- 값이 없는 필드와 배열의 문자열 원소는 `""`다. `null` 대입과 비교, `delete`, 인덱스에 쓰기는 허용하지 않는다. 문자열 자체는 수동 모드와 ARC 모두 자동으로 관리한다. 객체로 감싸야 하는 코드와 클로저에는 기존 [String](../../stdlib/core/boxing.dum) 클래스가 쓰인다.
- 외부에서 받은 내용에 `%`가 들어갈 수 있으므로 출력할 때는 `printf("%s", value)`처럼 서식과 값을 구분한다.

## UTF-8 읽기와 검색

`string s = "A한😀";`에서 `s.Length`는 3, `s.ByteLength`는 8, `s[1]`은 정수 54620이다. 인덱스는 0부터 시작하며 유니코드 스칼라 값 단위다. 결합 문자가 따라오는 글자나 여러 이모지의 조합은 화면에 보이는 글자 수와 다를 수 있다.

| 표현 | 결과 |
| --- | --- |
| `s.IsEmpty()` | `false` |
| `s.Substring(1, 2)`, `s.Substring(3, 0)` | `"한😀"`, `""` |
| `s.IndexOf("😀")`, `s.IndexOf("B")`, `s.IndexOf("")` | `2`, `-1`, `0` |
| `s.StartsWith("A")`, `s.EndsWith("😀")`, `s.Contains("한")` | 모두 `true` |
| `s.Replace("한", "B")` | `"AB😀"`. 왼쪽부터 겹치지 않는 항목을 모두 바꾼다. |
| `s.Trim()` | 양 끝에서 ASCII 공백, 탭, 줄바꿈, 캐리지 리턴, 수직 탭, 폼 피드를 제거한 값 |

문자 위치를 찾을 때 UTF-8을 앞에서부터 읽는다. 긴 문자열에서 `s[i]`를 매번 다시 호출하는 반복문은 비용이 커질 수 있다. 잘못된 UTF-8과 내부 NUL은 허용하지 않는다. 음수 위치와 개수, 범위를 벗어난 접근, `Replace`의 빈 검색어는 실행 오류다.

## 반복 연결

[빌더 예제](../../test/string/text/builder.dum)는 `-I stdlib/text`로 컴파일한다. `Reserve`의 단위는 바이트다. `Append`는 문자열, 정수, 실수, 논리값을 받는다. `ToString()`은 결과를 복사하므로 `Clear()`로 버퍼를 재사용해도 이전 결과가 보존된다.

```dum
import StringBuilder;
void printf(string fmt, string value);

int main() {
    local StringBuilder b = new StringBuilder();
    b.Reserve(128);
    b.Append("HP ");
    b.Append(75);
    string saved = b.ToString();
    b.Clear();
    b.Append("MP ");
    b.Append(20);
    printf("%s", saved + " / " + b.ToString());
    return 0;
}
```

## 분할과 서식

[Text](../../stdlib/text/Text.dum)는 `List`와 `StringBuilder`를 가져온다. `Split(input, separator)`와 `input.Split(separator)`는 연속 구분자와 끝 구분자가 만드는 빈 항목도 돌려준다. 구분자는 비어 있으면 안 된다.

```dum
import Text;
void printf(string fmt, string value);

int main() {
    local List<string> args = Split("한::두::::", "::");
    printf("%s", Format("{{{1}}}/{0}/{3}", args));
    return 0;
}
```

```powershell
.\x64Debug\dl.exe -I stdlib/text -I stdlib/collections test/string/text/format.dum -o formatting
.\x64Debug\dvm.exe formatting.vm
```

출력은 `{두}/한/`이다. `{0}`은 첫 번째 값이며 `{{`와 `}}`는 중괄호를 그대로 출력한다. 닫히지 않은 중괄호, 숫자가 아닌 자리 표시자, 없는 인덱스는 실행 오류다.

수동 모드에서는 위 예제처럼 `local`을 사용하거나 빌더와 결과 리스트를 직접 해제한다. ARC 사용 시 [공통 실행 안내](2026-12-16_Dumlet_표준_라이브러리_1.0_사용_안내_completed.md#여러-모듈과-arc)를 따른다. 엔진 배포본은 `-I script/stdlib` 하나로 두 모듈을 찾을 수 있다. 새 프로그램을 배포할 때는 컴파일러와 DVM, FFI DLL을 함께 갱신한다.
