@echo off
setlocal
pushd "%~dp0\..\.."
if not exist "x64Debug\dumlet.exe" (
    echo Build dumlet.sln for Debug x64 first. 1>&2
    goto failure
)
if not exist "%VULKAN_SDK%\Include\vulkan\vulkan.h" (
    echo Set VULKAN_SDK to the Windows Vulkan SDK directory. 1>&2
    goto failure
)
set "PATH=%VULKAN_SDK%\Bin;%PATH%"
if not exist "out\halo" mkdir "out\halo"
x64Debug\dumlet.exe --backend=spirv --verify-ir -o out\halo\tidal_halo.spv samples\spirv\tidal_halo.dum 1>&2 || goto failure
cl /nologo /std:c11 /O2 /I"%VULKAN_SDK%\Include" samples\spirv\viewer.c /Foout\halo\viewer.obj /Feout\halo\viewer.exe /link /LIBPATH:"%VULKAN_SDK%\Lib" vulkan-1.lib user32.lib gdi32.lib 1>&2 || goto failure
out\halo\viewer.exe out\halo\tidal_halo.spv out\halo\tidal_halo.layout.json %*
set "rc=%errorlevel%"
popd
exit /b %rc%
:failure
popd
exit /b 1
