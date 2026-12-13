# dumlet

dumlet은 C++과 Java 문법을 바탕으로 만든 스크립트 언어입니다. 컴파일러와 가상머신, 디버거를 함께 제공합니다.

공식 소스 파일 확장자는 **`.dum`**입니다. 기존 스크립트와 라이브러리의 확장자를 함께 변경하세요. 예를 들어 `import List;`는 `-I`로 지정한 폴더에서 `List.dum`을 찾습니다. 디버거 중단점에도 `b arr_01.dum 10`처럼 새 파일명을 사용합니다.

- [빌드와 실행](#빌드와-실행)
- [구문 분석](#구문-분석)
- [테스트](#테스트)
- [외부 함수 연동](#외부-함수-연동)
- [미구현 기능 목록](#미구현-기능-목록)

## 빌드와 실행

1. Visual Studio에서 C++ 데스크톱 개발 도구와 Windows 10 SDK를 준비합니다. 기본 도구 집합은 VS 2019의 v142입니다.
2. `RapidJsonIncludeDir` 환경 변수에 RapidJSON의 `include` 경로를 지정합니다. 컴파일러가 이미 `rapidjson/document.h`를 찾을 수 있다면 이 단계를 생략합니다.
3. [dumlet.sln](dumlet.sln)을 열어 Debug와 x64를 선택하고 솔루션을 빌드합니다.

VS 2022의 Developer PowerShell에서 v143으로 빌드하려면 아래처럼 실행합니다. `RapidJsonIncludeDir`에는 `rapidjson` 폴더의 상위 경로를 지정합니다.

```powershell
msbuild dumlet.sln /m /p:Configuration=Debug /p:Platform=x64 /p:PlatformToolset=v143 /p:RapidJsonIncludeDir=C:\rapidjson\include
```

저장소 루트에서 다음 예제를 실행하면 `100`이 출력됩니다.

```powershell
.\x64Debug\dl.exe test\arr_01.dum -o x64Debug\out
.\x64Debug\dvm.exe x64Debug\out.vm
```

문제가 있으면 재현할 수 있는 스크립트와 실행 명령, 예상 결과와 실제 결과를 GitHub 이슈에 남겨 주세요.

## 백엔드 선택과 진단

기본 설정은 O0과 스택 할당입니다. 컴파일러를 직접 호출할 때는 이전의 `-o out.ssa` 대신 `-o out.vm`을 지정합니다. 드라이버의 출력 기본명은 확장자를 뺀 형태를 유지합니다. 두 도구 모두 `--backend=dvm`을 허용합니다.

* `--opt=1`은 SSA 변환, 상수 전파, 분기·중복식·죽은 코드 정리를 수행합니다.
* `--opt=2`는 지배 관계를 이용한 공통식 제거, 지역 메모리 접근 정리, 루프 불변식 이동과 기계 명령 정리를 추가합니다. [ARC·SSA 최적화](docs/dumlet-arc-ssa-optimization-plan.md)는 작은 스칼라 함수 인라이닝, 비소유 포인터 승격, Memory SSA 기반 중복 읽기 제거, 자동 참조 증감 제거, 제한적인 객체 스택 할당과 정수 루프 완전 전개를 수행합니다.
* O2에서 `--disable-pass=ssa-opt`로 새 최적화를 모두 끌 수 있습니다. `--disable-pass=inline`처럼 `ptr-ssa`, `inline`, `memory-ssa`, `load-cse`, `arc-opt`, `stack-objects`, `unroll`을 개별 지정할 수도 있습니다. 여러 개를 끄려면 옵션을 반복하세요. `memory-ssa`를 끄면 이를 사용하는 읽기·ARC·스택 변환도 건너뜁니다. 부분 전개 실험에는 `--unroll-factor=2` 또는 `--unroll-factor=4`를 사용합니다.
* `--regalloc=linear`로 선형 스캔 할당을 켭니다. `-d`는 `--opt=0 --regalloc=stack`에서만 동작합니다.
* `--verify-ir`는 패스별 검증을 켭니다. `--dump-ir`에 매번 새 폴더를 지정하면 소스 위치가 포함된 IR, 각 변환 결과, 기계 명령과 할당 위치를 대조할 수 있습니다.
* `stats.txt`에서 패스별 후보·적용·거부 건수와 명령·블록 증감을, `timings.txt`에서 소요 시간(ms)을 확인합니다. O2의 `memory-ssa.txt`에는 읽기 최적화 직전 각 메모리 사용·정의와 합류 지점이 기록됩니다.

```powershell
.\x64Debug\dl.exe --opt=1 --regalloc=linear --verify-ir --dump-ir=test\tmp\ir1 test\arr_01.dum -o x64Debug\arr
.\x64Debug\dvm.exe x64Debug\arr.vm
.\x64Debug\dl.exe --opt=0 --regalloc=stack test\arr_01.dum -o x64Debug\reference
```

결과가 다르면 두 실행의 명령, 소스와 덤프를 함께 보관합니다. [검사 실행 방법](test/backend/README.md)과 [전환 검증 기록](test/backend/results.md)에서 비교 대상과 기존 실패를 확인할 수 있습니다.

배포 파일을 확인하려면 네 가지 구성을 빌드하고 `.\copy_to_engine.bat test\tmp\package`처럼 **빈 준비 폴더**를 지정합니다. 인자를 생략하면 기존 엔진 경로에 직접 복사합니다. [배포 검사](test/backend/cutover.py)는 별도 임시 폴더에서 도구 목록과 DLL 의존성, 산술 스크립트의 실행 결과를 확인합니다.

## 구문 분석

[dumlet 문법](docs/dumlet-grammar.md)에 정의된 구문을 C++17 렉서와 재귀 하향 파서가 읽고 바로 AST를 만듭니다. 빌드나 실행에 ANTLR4, Java 또는 별도 코드 생성 과정이 필요하지 않습니다. [dumlet.g4](dumlet.g4)는 전환 당시의 문법을 비교할 수 있도록 보관합니다.

```powershell
.\x64Debug\dumlet.exe --dump-tokens test\arr_01.dum
.\x64Debug\dumlet.exe --parse-only -I test\test_import test\import_04.dum
.\x64Debug\dumlet.exe --dump-ast test\closure_05.dum
```

`--dump-tokens`는 한 파일의 토큰 배열을 JSON으로 출력합니다. `--parse-only`는 여러 입력과 import를 검사하며 `main` 함수나 출력 파일을 요구하지 않습니다. `--dump-ast`는 제네릭을 인스턴스화하기 전의 AST를 JSON으로 출력합니다. 파일 위치는 1부터 시작하는 행과 0부터 시작하는 열로 표시합니다.

향상된 `for`, `instanceof`, 식에 붙는 명시적 타입 인자, 레이블을 지정하는 `break`와 `continue`는 구문만 인식합니다. 실행 코드가 필요한 경우에는 해당 위치에 미지원 오류를 출력합니다. 컴파일 오류가 발생하면 드라이버는 실패를 반환하며 기존 실행 파일을 교체하지 않습니다.

## 주요 특징

* C++과 Java에 익숙한 개발자가 쉽게 사용할 수 있습니다.
* dumlet은 Java와 마찬가지로 포인터 문법이 없습니다.
* Generics, 고차함수등의 기능을 지원하여 최신의 프로그래밍 언어 트렌드를 반영하였습니다.
* 기존의 언어에서 복잡한 문법을 삭제하여 간단한 컨텐츠 개발에 특화되었습니다.
* C언어 기반의 작고 빠른 가상머신으로 어디에나 포팅 가능합니다.
* 인터프리터 언어와는 달리 중간언어 => 실행코드 를 거치며 최적화가 적용되어 속도가 빠릅니다.
* Java 와는 달리 garbage collector 대신에 Automatic Reference Counting(ARC) 방식으로 메모리를 관리합니다.
 * GC 에 비해 ARC 는 쓰레기 메모리를 정리하기 위하여 가상 머신 전체를 멈추는 'Stop the world' 를 하지 않아도 되는 장점이 있습니다.
 * **한순간도 멈추지 않아야 하는 자동차용 소프트웨어에 개발에 적당합니다.**
* Foreign Function Interface(ffi) 를 통하여 기존의 C/C++ 라이브러리와 함수들을 쉽게 dumlet과 연동하여 사용할 수 있습니다.

# 프로그램 시작점
* 프로그램의 시작점은 main 함수 입니다.

``` java
int main()
{
}
```

# 변수
* 변수의 정의는 c/c++/java 와 유사하게 정의 합니다.
 * '타입 변수명' 형식으로 정의 합니다..
* 기본 타입은 bool, int, float, string 네가지만 지원 합니다..

``` java
bool a = true;
int b = 42;
float c = 39.5f;
string d = "hello world";
```
## local 변수
* 클래스와 배열 변수는 new 연산자를 통하여 힙 메모리에 할당됩니다.
* local 키워드는 힙에 할당된 메모리를 스택메모리에 할당된 것 처럼 동작하도록 합니다.
* 아래 예를 보면 a1 은 자동으로 삭제되지 않지만, aa는 선언된 블록을 넘어가면 자동으로 삭제 됩니다.

``` java
int main() {
    AA a1 = new AA();
    {
        // 이 block 을 벗어날 때 자동으로 delete aa; 수행
        local AA aa = new AA();
    } 
    printf("hello");
    return 0; 
}
```


# 문자열 출력
* 표준 문자열 출력은 printf 함수를 사용합니다. 사용법은 c언어의 printf 함수와 대동소이합니다.
* 포멧 출력 (복잡한 포멧 지정 방식은 지원하지 않습니다.)
 * %d : 정수
 * %f : 실수
 * %s : 문자열

``` java
printf("hello world %d", 10); // 'hello world 10' 출력 
```

# 함수
* 함수는 c/c++/java의 문법과 유사하게 정의 합니다.
 * '리턴타입 함수명(파라미터 목록) {}' 형태로 정의 합니다.

``` java
int sum(int a, int b)
{
  return a + b;
}
```

# 연산자

## 이항 연산자
* +, -, *, /, %

``` java
int a = 4 + 7 / 8 * 5;
```

## 이항 대입 연산자
* +=, -=, *=, /=, %=

``` java
int a = 0;
a += 5;
```

## 증감 연산자
* ++, --
 * 참고 1 : 후치표현만 허용됩니다. 전치표현은 지원되지 않습니다.
 * 후위 증감식의 결과는 변경 전 값입니다. 함수 호출에서 변수의 주소를 먼저 계산한 뒤 모든 인자 식의 처리가 끝나고 그 값을 읽는 경우에 주의하세요.

``` java
int a = 0, b;
a++; // 1 이 된다.
++a; // 오류

b = a++; // b는 1이고 a는 2입니다.
```

## new, delete 연산자
* 기본타입이 아닌 클래스와 배열 변수는 new 연산자를 통하여 메모리에 할당후 사용 하여야 합니다.
* 메모리를 해제하기 위해서는 delete 명령어를 사용합니다.

``` java
int[] a = new int[10]; // new 연산자로 배열 할당
delete a; // 배열 변수 a 에 할당된 메모리를 해제
```

# 배열
* 배열은 '타입[]' 형태로 표현합니다.
* 배열은 new 명령어를 통하여 메모리에 할당후 사용 하여야 합니다.

``` java
int[] a; // 1차원 배열의 참조를 선언
a = new int[10]; // 1차원 배열 할당

int[] c = new int[] {6, 7, 8, 9, 10}; // new 연산자에 초기화 문법을 지원한다. 이때 c는 int[5] 형으로 연역됩니다.

int[] b = {1, 2, 3, 4, 5}; // 배열 초기화 문법. 자동으로 메모리에 할당과 동시에 초기화 값으로 초기화 됩니다.

int aa = a[8]; // aa에 0 저장
int cc = c[1]; // cc에 7 저장
int bb = b[4]; // bb에 5 저장

```

# 클래스
* 사용자 정의 타입으로 class 을 지원합니다.
* java 의 문법과 유사합니다.
 * _private, public 같은 접근지정자는 아직 구현되지 않습니다._
 * _내부클래스(inner class)는 아직 지원되지 않습니다._

``` java
class hello 
{
  int a;

  hello() { // 생성자
  }
  ~hello() { // 소멸자
  }
};
```

* 클래스의 인스턴스는 new 명령어를 사용하여 할당합니다.

``` java
hello h; // hello 클래스의 참조 변수 생성
h = new hello(); // hello 객체를 힙에 할당하고, 변수 h 에 연결합니다.
```

## 클래스의 상속
* 클래스의 상속은 extends 키워드를 사용하여 수행합니다.
* 클래스는 단일 상속만을 지원합니다. (Java 와 동일)

``` java
class base {
  int a;
}

class derived extends base { // 클래스의 상속
  int b;  
};
```


## 클래스 멤버 접근
* 클래스 멤버에 접근하기 위해서는 '.' 를 사용합니다.

``` java
class hello {
  int a;
  void print() {
    printf("hi %d", a);
  }
};

hello h = new hello();
h.a = 99; // 클래스 멤버 변수 접근
h.print(); // 클래스 멤버 함수 호출
// 'hi 99' 출력
```

# 인터페이스
* interface 는 Java 의 interface 와 유사합니다.
* interface는 데이터 멤버를 가질 수 없습니다.
* interface 멤버 함수는 함수 몸체를 가질 수 없습니다.
* **interface 를 구현한 클래스는 interface 의 모든 멤버 함수들을 구현해야 합니다.**
* interface 는 다중 상속이 가능합니다.
* interface 는 implements 키워드를 사용하여 사용 가능합니다.

``` java
interface AA { // interface 정의
    void hi1();
    void hi2();
};
interface BB { // interface 정의
    void hello1();
    void hello2();
};
class CC {
    int c;    

    CC() {
        c = 99;
    }    
    void world() {
        printf("world%d", c);
    }
}
class DD extends CC implements AA, BB { // interface 구현
    int d;
    
    DD() {
        d = 1;
    }    
    void hi1() {
        printf("hi%d", c);
    }
    void hi2() {
        printf("hi%d", d);
    }
    void hello1() {
        printf("hello%d", c);
    }
    void hello2() {
        printf("hello%d", d);
    }
};

int main() {
    DD dd = new DD();

    // interface 캐스팅
    AA aa = dd; 
    BB bb = dd;

    // interface 함수 호출    
    aa.hi1();
    aa.hi2();
    bb.hello1();
    bb.hello2();
    dd.world();
        
    return 0; 
}
```

# enum 열거형
* C/C++과 유사한 열거형 타입이 지원됩니다.
* 열거형은 int 값만을 가질 수 있습니다.
* C/C++ 언어와는 다르게 열거형 값을 사용하기 위해서는 항상 '열거형이름.열거값' 형식으로 써야 합니다.

``` cpp
enum NUM {
  A1 = 99,
  A2, // 100 이 할당됨
  A3  // 101 이 할당됨
};

void foo(NUM n) {...} // 열거형을 파라미터로 받아 들임.

foo(NUM.A2); // 항상 열거형의 이름을 통해 열거형값에 접근해야 함
```


# 주석
* 한줄 주석 : //
* 여러줄 주석 : /**/

``` java
// 이것은 한줄 주석입니다.
/*
이것은 
여러줄
주석입니다.
*/

```
# 제어문
## 조건문
* 조건문은 if, switch 를 통하여 실행 가능합니다.
* if문의 문법은 c/c++/java 와 대동소이 합니다.

``` java
int max(int a, int b) {
    if (a > b) {
        return a;
    } else {
        return b;
    }
}
```
* switch 문의 문법은 c/c++/java 와 대동소이 합니다.
* switch 문의 비교 변수로 올 수 있는 타입은 int, enum 타입뿐입니다.

``` cpp
switch(a)
{
  case 0:
  printf("hello");
  break;

  case 1:
  printf("world");
  break;

  default:
  printf("hi");
  break;
}
```

## 반복문
* 반복문은 for, while, do-while 을 지원합니다.

``` cpp
for (int i = 0; i < 10; i++)
{
  printf("%d", i);
}
// '0123456789' 출력

int a = 0;
while(a < 10)
{
  printf("%d", a);
  a++;
}
// '0123456789' 출력

int b = 0;
do
{
  printf("%d", a);
  b++;
}
while(b < 10)
// '0123456789' 출력
```

# generics
* generics 는 java/c++ 등의 언어에서 지원하는 타입 변경이 가능한 일반 클래스/함수를 지원하는 기능입니다.
* generics 의 문법은 java 의 문법과 유사합니다.

## generic 클래스
### generic 클래스 의 선언
* 클래스의 이름 뒤에 꺽쇄('<', '>') 기호 사이에 **타입 파라미터** 를 지정합니다.
* 타입 파라미터는 해당 클래스 안에서 평범한 타입처럼 사용 할 수 있습니다.

``` java
class AA <T, S> {
    T t;
    S s;
}
```

### generic 클래스의 사용
* generic 클래스는 꺽쇄 사이에 이미 존재하는 타입을 지정하여 실체화(instantiation)하여 사용 할 수 있습니다.
* 실체화를 할 때는 generic 클래에서 정의한 타입 파라미터의 개수를 정확하게 맞추어야 합니다.

``` java
AA<int, float> a1 = new AA<int, float>(); // 실체화 됨(instantiation)
a1.t = 10;
a1.s = 2.0f;

AA<int, int, int> a2 = new AA<int, int, int>(); // 오류 : class AA 의 타입 파라미터의 개수에 맞추어야 함.

```

## generic 함수
* 클래스 이외에도 함수도 generic 으로 선언할 수 있습니다.


### generic 함수의 선언
* generic 함수의 선언은 함수 앞에 꺽쇄('<','>') 사이에 타입 파라미터를 명시함으로서 선언 할 수 있습니다.
* generic 함수은 클래스 멤버로 선언 할 수도 있습니다.

``` java
// generic function
<T, S> void foo(T t, S s) {
    ...
}

class BB <T> {
    T t;
    // class 멤버 generic function
    <T, S> void poo(T t, S s) { // T 는 generic function 의 선언을 따라간다.
        ...
    }
}
```
* 만약 generic 클래스의 타입 파라미터와 generic 함수의 타입 파라미터가 겹치면, generic 함수의 타입 파라미터가 우선순위를 갖습니다.

### generic 함수의 사용
* generic 함수는 별도의 타입 지정 없이, 타입 추측만으로 자동으로 실체화 합니다.

``` java
foo(10, 2.0f); // T 는 int, S 는 float 으로 타입 추측을 통해 실체화 함
foo(99, 100); // T 는 int, S 는 int 으로 타입 추측을 통해 실체화 함

BB<int> b1 = new BB<int>();
b1.poo(a1, 2.0f); // poo 의 T 는 AA<int, float> , S 는 float 으로 타입 추측을 통해 실체화 함
b1.poo(99, 100); // poo 의 T 는 int , S 는 int 으로 타입 추측을 통해 실체화 함
```
* 타입 추측은 함수의 파라미터에 등장한 타입만을 대상으로 삼습니다. 반환 타입에 타입 파라미터가 있으면 타입을 추측 할 수 없어 오류가 됩니다.

``` java
<R, S> R poo(S s) { ... } 
poo(3.0f); // 오류 : R 을 추측 할 수 없음
```

## generic type bound (미구현)
* 타입 파라미터에 경계를 주면 타입 추측에 실패하더라고 경계타입으로 실체화를 할 수 있습니다.
* generic 클래스와 generic 함수 양쪽 모두에서 type bound 기능을 사용할 수 있습니다.

``` java
<R extends int, S> R poo(S s) { // R 을 추측 할수 없지만 int 로 실체화 됨
    ...
}

poo(2.0f); // R 은 int, S 는 float 으로 추측됨
```

# 고차함수
* dumlet에서는 고차함수를 지원합니다. 고차함수란 함수를 인자로 받거나, 함수를 반환하는 함수를 말합니다. 이 개념은 프로그래밍 언어에서 함수형 프로그래밍 패러다임에서 중요한 역할을 합니다. 고차함수를 사용하면 코드를 더 추상화하고 모듈화할 수 있으며, 코드의 재사용성과 유지보수성을 향상시킬 수 있습니다.

## 기본적인 문법
### 함수 타입 변수 선언
* 고차 함수는 함수타입 변수에 저장 할 수 있습니다.
* 아래와 같이 함수타입 변수를 선언 할 수 있습니다.

``` java
int main() {
    ()->void hello; // 함수 타입 변수
    (int)->float hello1; // 함수 타입 변수  
    return 0; 
}
```

### 고차함수 정의
* 고차함수는 () 안에 파라미터 정의하고, -> 뒤에 반환타입을 정의하는 방법으로 정의 합니다.
* {} 안에 실행할 코드를 정의 합니다.

``` java
int main() {
    ()->void hello = ()->void { // 고차 함수 정의
        printf("world");
    };
    
    hello(); // world 출력
    return 0; 
}

```
## 변수 포획(Variable Capture)
* 고차함수 안에서 외부 변수를 참조하면 자동으로 포획되어 해당 변수는 수명주기를 넘어서 생존할 수 있습니다.
* 아래 예에서 a 는 포획됨과 동시에 class Int 로 Boxing 됩니다. 그리고 heap 메모리에 할당되어 main() 함수의 스코프의 수명주기 밖에 존재하게 됩니다.

``` java
// Primitive type boxing test
()->void foo() {
    int a = 99;    
    ()->void hello = ()->void {
        printf("hello%d", a); // 변수 a 포획
        a++; // 변수 a 포획
    };    

    return hello; 
}

()->void world = foo();
world(); // world99 출력. 포획된 변수 a 의 생명주기는 world 가 삭제될 때까지 입니다.

```

# Automatic Reference Counting(ARC) 메모리 관리
* ARC 는 Garbage Collector 와 비슷한 역할을 하는 메모리 관리자 입니다. (Apple 의 Swift 언어가 ARC 를 사용하여 메모리 관리를 합니다.)
* 객체의 참조 수가 0이 되면 수거 대기열에 등록되고 `clearmem()`이 호출될 때 실제로 해제됩니다. 아래 예제처럼 일반적인 지역 객체는 직접 `delete`할 필요가 없습니다.
* 지역 변수와 값으로 전달한 매개변수, 객체 필드, 참조 배열의 각 원소와 클로저의 캡처 필드가 참조를 보유합니다. 인자 계산과 반환 중에 필요한 임시 보호는 `refcnt()`에 포함되지 않습니다. 서로 참조하는 객체는 한쪽 참조를 직접 끊어야 합니다.
* ARC로 컴파일한 새 VM 파일은 `!arc_v2`로 시작합니다. 컴파일러와 DVM을 함께 빌드하세요. 새 DVM은 기존 형식도 읽습니다. [수정 내역](docs/dumlet-arc-fix-plan.md)과 [수명·힙 검사](test/backend/arc/README.md)를 참고하세요.

## ARC 사용법
* **ARC 를 사용하기 위해서는 dl.exe 에서 -r 옵션을 주고 컴파일을 해야 합니다.**
* **실행시에도 dvm.exe 에 -r 옵션을 사용해야 ARC 가 적용됩니다.**
* ARC 를 코드에서 사용하기 위해서는 refcnt.dum 를 import 할 필요가 있습니다.

``` java
import refcnt; // ARC 를 사용하기 위해서는 import 해 주어야 함.

class AA {
    int a;
    ~AA() {
        printf("AA");
    }
};

class BB {
    float b;
    ~BB() {
        printf("BB");
    }
};

class CC {
    AA aa;
    BB bb;
    ~CC() {
        printf("CC");
    }
};

int main() {
    CC cc = new CC();
    cc.aa = new AA(); // class 멤버 객체도 cc 삭제시 자동으로 해제된다.
    cc.bb = new BB();
    return 0; // return 문이 실행되기 전에 reference count 가 0 이 되는 메모리를 자동으로 해제
}
```

### refcnt.dum

``` java

// refcnt.dum
void setref(object o);
int refcnt(object o);
void incref(object o);
void decref(object o);
object deadmem();
void reg_deadmem();

void clearmem() {
    reg_deadmem(); // 눈먼 메모리 삭제 목록에 등록
    object obj = deadmem(); // ref count 1
    setref(obj); // 강제로 ref count 0 으로 설정
    while (obj != null) {
        delete obj; 
            
        obj = deadmem();
        setref(obj); // 강제로 ref count 0 으로 설정
    }
}
```
## clearmem() 함수의 호출
* ARC 에서 메모리의 삭제는 refcnt.dum 안에 정의된 clearmem() 에서 수행합니다.
* 컴파일러는 조기 반환과 `void main()`의 자연 종료를 포함해 `main()`의 모든 종료 경로에서 지역 참조를 정리한 뒤 `clearmem()`을 호출합니다. 긴 반복문에서 더 일찍 수거하려면 필요 없는 참조를 `null`로 비운 뒤 `clearmem()`을 호출하세요.
* 만약 main() 함수 안에서 독자적인 실행 loop 를 만들 경우 loop 의 끝에 clearmem() 을 명시적으로 호출해 주어야 합니다.
 * 이렇게 해야 실행 loop 의 마지막에서 죽은 메모리를 해제 할 수 있습니다. 

``` java
import refcnt;

int main() {
    while(true)
    {
        ...
        clearmem(); // 내부 loop 를 갖는 경우 사용자가 loop 안에서 명시적으로 clearmem() 을 호출해 주어야 함.
    }
    // 자동으로 clearmeme(); 이 삽입됨.
    return 0; 
}
```





## 연산자 재정의

클래스의 멤버 함수 또는 전역 함수로 [연산자 24종](docs/dumlet-operator-overloading-plan.md)을 재정의할 수 있습니다. 비트 연산자는 `&`, `|`, `^`, `~`, `<<`, `>>`, `&=`, `|=`, `^=`, `<<=`, `>>=`를 지원합니다.

```dum
class Mask {
    int bits;
    void operator|=(int mask) { bits |= mask; }
    int operator&(int mask) { return bits & mask; }
    bool operator[](int index) { return (bits & (1 << index)) != 0; }
}

int operator&(int left, Mask right) { return left & right.bits; }

int main() {
    Mask flags = new Mask();
    flags.bits = 0;
    flags |= 5;
    if (flags[2]) {
        return (flags & 4) - (4 & flags);
    }
    return 1;
}
```

`flags & 4`는 `flags.operator&(4)`를, `4 & flags`는 `operator&(4, flags)`를 호출합니다. 복합 대입은 함수 안에서 객체를 변경합니다. `operator[]`의 결과는 읽기 전용입니다. 재정의한 `&&`와 `||`는 양쪽을 모두 평가합니다.

# 미구현 기능 목록
* ~~interface 문법~~
* super. 접근
* ~~higher-order function~~
* ~~Generics~~
* coroutine
* ~~(취소)garbage collection~~
* vararg (가변 파라미터)
* inner class
* class 멤버 접근 제한자 : public, private, protected
* 변수 한정자 : const, static
* generic type bound
* ~~local 키워드~~
* ~~reference counter~~


# 테스트

## 실행 파일

| 파일 | 역할 |
| --- | --- |
| `dl.exe` | [컴파일러 드라이버](ddriver/README.md). 입력과 옵션을 정리해 컴파일러를 한 번 실행합니다. |
| `dumlet.exe` | 스크립트에서 직접 DVM 실행 코드(`.vm`)를 생성합니다. |
| `dvm.exe` | 가상머신에서 실행 코드를 실행합니다. |
| `dvm_ffi.dll` | 가상머신과 외부 함수를 연결합니다. |
| `ddb.exe` | 디버그 정보가 포함된 스크립트를 디버깅합니다. |

## 컴파일과 디버깅

`dl.exe`에 소스 파일을 전달하고 `-o` 뒤에 확장자를 뺀 출력 이름을 지정합니다. 디버깅할 때는 `-d`를 추가합니다. 생성된 `.obj.json`과 `.vm` 파일을 같은 위치에 두고 `ddb.exe`로 실행합니다.

```powershell
.\x64Debug\dl.exe -d test\arr_01.dum -o x64Debug\out
.\x64Debug\ddb.exe x64Debug\out.vm
```

디버거에서 아래 명령을 한 줄씩 입력합니다. `r`로 실행하면 [arr_01.dum](test/arr_01.dum)의 10번째 줄에서 멈춥니다. `c`로 계속 실행하면 `100`이 출력됩니다.

```text
b arr_01.dum 10
r
c
exit
```

### 저작툴용으로 컴파일
* main() 함수 내에 자체적인 while(true) 루프를 갖지 않는 형태의 프로그램을 지원하기 위해 -c 옵션을 사용할 수 있다.

``` shell
.\x64Debug\dl.exe -c test\arr_01.dum -o x64Debug\out
```

* 일반적인 단독 프로그램은 아래처럼 자체적인 while 루프를 내부에 포함하고, 이 while 루프를 탈출하지 않으면서 프로그램을 구동한다.
* 만약 단독프로그램이 아니라 외부의 프로그램의 일부로서 실행되려면 아래와 같은 구조는 사용하기 어려워진다. 

``` java
int main() {
    bool exit = false;
    while(!exit) {
        do_something();
    }
}
```

* 프로그램 전체가 외부 루프의 일부로서 동작하기 때문에, 스크립트 입장에서 보면 매번 새롭게 실행되는 것과 동일하다.
* 새롭게 실행된다는 것은 힙과 전역에 저장된 메모리들이 초기화 된다는 것을 의미한다.
* -c 옵션은 이전 루프에서 생성한 값들을 지우지 않고 보존한다.

``` java
// outer loop
int main() {
    do_something();
}
// outer loop 
```




## dvm 실행 방법
* 위의 과정으로 컴파일이 완료되면 '.vm' 이란 확장자가 붙은 파일이 생성됩니다.
* 아래의 명령어를 통해 가상머신을 통하여 프로그램을 실행 시킬수 있습니다.

``` shell
.\x64Debug\dvm.exe x64Debug\out.vm
```
### 옵션
* -v : 디버그 메세지 출력
* -t : -c(-init_once) 옵션 테스트용으로 초기화를 1번하고 실행을 2번 시킴


## 자동 테스트

저장소 루트에서 Python 3.9 이상으로 실행합니다. 별도 패키지는 필요하지 않습니다.

```powershell
python run_test.py x64Debug
python run_single_test.py x64Debug class_04.dum
python run_test.py x64Debug --output-dir test\tmp\comparison --jobs 4
python test\grammar\run.py x64Debug\dumlet.exe
python test\frontend\lexer_test.py x64Debug\dumlet.exe
python test\frontend\parser_test.py x64Debug\dumlet.exe
python test\frontend\execution_test.py x64Debug\dumlet.exe
python test\frontend\driver_test.py x64Debug\dumlet.exe
```

[문법 검사](test/grammar/README.md)는 [공식 문법](docs/dumlet-grammar.md)의 구문 규칙 121개와 어휘 규칙 148개를 대조합니다. 정상 입력의 토큰·AST, 잘못된 입력의 진단, 실행 가능한 예제의 VM 출력을 검사합니다. 문법 문서에 추가된 규칙에 대응하는 사례가 없으면 실패합니다.

전체 회귀 검사는 `test` 바로 아래의 `.dum` 파일을 실행합니다. 실패한 테스트가 있으면 종료 코드 1을 반환합니다. 기본 산출물 폴더는 `test/tmp`이고 실패 목록은 루트의 `test_log.txt`에 기록합니다. `--output-dir`을 지정하면 해당 폴더에 두 결과를 모두 저장합니다. [전환 검증 기록](docs/dumlet-top-down-parser-plan.md#검증-결과)에 기존 실패와 새 파서 전용 검사 결과를 구분해 두었습니다.

서로 다른 빌드의 토큰과 AST를 비교할 때는 두 실행 파일 모두 덤프 옵션을 지원해야 합니다. 첫 번째 빌드로 `python test/frontend/snapshots.py x64Debug/dumlet.exe test/tmp/before`를 실행하고, 다음 빌드로 출력 경로를 바꾸고 `--reference test/tmp/before`를 추가합니다. 차이가 있는 파일은 종료 코드와 함께 보고합니다.

## 테스트파일의 작성
* 테스트는 main() 함수내에 테스트 결과를 출력하는 코드를 작성합니다.
* 예상되는 결과는 하단 주석 내의 '>>> <<<' 안에 기록합니다.
* 작성한 테스트 파일을 test 폴더에 복사합니다.
* 위에서 설명한 테스트를 수행하면 자동으로 결과값을 비교하여 결과를 출력합니다.

``` cpp
// external functions
void printf(string s, int a); 


class AA {
    int a;    
    int b;
    
    AA() {
        b = 99;
        printf("constructor%d", b);
    }
    
    void hello()
    {
        printf("hello%d", b);
    }
};

// class 선언과 인스턴스 생성에 오류가 없는지 테스트
int main() {
    AA aa;
    aa = new AA();
    aa.b = 88;
    aa.hello();
    
    return 0; 
}

/*
>>>
constructor99hello88
<<<
*/
```



# 외부 함수 연동

가상머신은 함수 이름으로 FFI 슬롯을 찾습니다. 내장 함수는 [dvm_ffi.c](dvm/dvm_ffi.c)에, 외부 엔진 예제는 [dvm_external_ffi.c](dvm_ffi/dvm_external_ffi.c)에 등록합니다.

예를 들어 슬롯 32에 등록한 함수는 다음과 같습니다.

```c
dvm_ext_func_map[32] = "dumlet_scene_create";
ffi_converter_ptrs[32] = cv_dumlet_scene_create;
```

스크립트 쪽에서는 [ffi.dum](test/lib/ffi.dum)에 같은 이름으로 함수를 선언합니다. 호스트 프로그램은 [dvm_external_ffi.h](dvm_ffi/include/dvm_external_ffi.h)의 `set_ffi`를 통해 같은 슬롯에 실제 함수 포인터를 연결합니다. 예제의 엔진 호출 코드는 주석 처리되어 있으므로 실제 엔진과 연동하려면 변환 함수에서 해당 포인터를 호출하도록 구현해야 합니다.

정수 인자는 EDI, ESI, EDX, ECX, R8, R9 순서로 전달합니다. 6개를 초과하면 ESP를 기준으로 스택에서 4바이트씩 읽습니다. 실수 인자는 XMM0부터 전달합니다.
