@echo off
setlocal
rem Builds the SR recompiler from source\third_party\SR into temp\out\sr\SR.exe.
for %%I in ("%~dp0..\..") do set "root=%%~fI"
if not exist "%root%\temp\out\sr" mkdir "%root%\temp\out\sr"
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat"
if errorlevel 1 exit /b %errorlevel%
pushd "%root%\temp\out\sr"
cl /nologo /O2 /W3 /D_CRT_SECURE_NO_WARNINGS /EHsc /std:c++20 /I"%root%\source\third_party\SR\SR\udis86-1.6" %root%\source\third_party\SR\SR\*.c %root%\source\third_party\SR\SR\udis86-1.6\libudis86\*.c %root%\source\third_party\SR\SR\*.cpp /Fe:SR.exe
exit /b %errorlevel%
