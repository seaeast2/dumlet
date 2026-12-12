# ddriver

dumlet의 컴파일러 드라이버입니다. `dl.exe`는 같은 폴더에 있는 `dumlet.exe`와 `qbe.exe`를 순서대로 실행합니다. `-o`에 지정한 이름을 기준으로 중간 코드(`.ssa`)와 실행 코드(`.vm`)를 만듭니다.

실제 스크립트를 컴파일하려면 [dumlet.sln](../dumlet.sln)을 빌드하세요. 아래 예시는 저장소 루트에서 x64 Debug 빌드를 사용합니다.

```powershell
.\x64Debug\dl.exe -v test\arr_01.cs -o x64Debug\out
.\x64Debug\dvm.exe x64Debug\out.vm
```

[ddriver.sln](ddriver.sln)은 드라이버의 인자 전달을 확인하는 별도 솔루션입니다. 여기서 빌드하는 `testapp1`과 `testapp2`는 각각 `dumlet.exe`와 `qbe.exe`라는 이름으로 전달받은 인자를 출력합니다.
