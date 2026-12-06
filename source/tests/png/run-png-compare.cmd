@echo off
setlocal
rem Builds source\tests\png\png-compare.c with host-png.c and host-sys.c (32-bit, as the host) and
rem compares them with WIC on every PNG of game\data and on generated pictures of every format.
rem Output in temp\out\png-compare\. Exit code 0 when all pictures decode identically.
for %%I in ("%~dp0..\..\..") do set "root=%%~fI"
set "work=%root%\temp\out\png-compare"
if not exist "%work%" mkdir "%work%"
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvarsamd64_x86.bat" >nul
if errorlevel 1 exit /b %errorlevel%
cl /nologo /W4 /O2 /MT /std:c11 /I"%root%\source\host" /Fo"%work%\\" /Fe"%work%\png-compare.exe" "%~dp0png-compare.c" "%root%\source\host\host-png.c" "%root%\source\host\host-sys.c" windowscodecs.lib ole32.lib
if errorlevel 1 exit /b %errorlevel%
node "%~dp0make-synthetic.js" "%work%\synthetic"
if errorlevel 1 exit /b %errorlevel%
"%work%\png-compare.exe" "%root%\game\data" "%work%\synthetic"
exit /b %errorlevel%
