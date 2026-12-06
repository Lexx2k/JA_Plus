@echo off
setlocal
rem usage: build-sr.cmd <srcdir> <outdir>
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
if not exist "%~2" mkdir "%~2"
pushd "%~2"
cl /nologo /O2 /W3 /D_CRT_SECURE_NO_WARNINGS /EHsc /std:c++20 /I"%~1\udis86-1.6" "%~1\*.c" "%~1\udis86-1.6\libudis86\*.c" "%~1\*.cpp" /Fe:SR.exe
exit /b %errorlevel%
