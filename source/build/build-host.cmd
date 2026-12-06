@echo off
setlocal
rem Paths of the tracked layout (docs\source-layout-plan.md). Run from anywhere.
for %%I in ("%~dp0..\..") do set "root=%%~fI"
set "src=%root%\source\host"
set "out=%root%\temp\out"
set "adlmidi=%root%\source\third_party\libADLMIDI"
set "adlmidilib=%out%\adlmidi\Release"
if not exist "%out%" mkdir "%out%"
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvarsamd64_x86.bat"
if errorlevel 1 exit /b %errorlevel%
pushd "%src%"
set "jabuild=0"
for /f %%c in ('git -C "%~dp0." rev-list --count HEAD 2^>nul') do set "jabuild=%%c"
set "hostSources="
set "hostObjects="
for /f "usebackq delims=" %%F in ("%~dp0host-sources.txt") do call :addHostSource "%%F"
if not defined hostSources exit /b 1
call :addHostSource host-platform-win32.c
call :addHostSource host-platform-os-win32.c
for %%F in ("%root%\source\third_party\lua\*.c") do call :addHostSource "..\third_party\lua\%%~nxF"
cl /nologo /DJA_BUILD_NUMBER=%jabuild% /W4 /O2 /MT /std:c11 /I"%adlmidi%\include" /Fo"%out%\\" /c %hostSources%
if errorlevel 1 exit /b %errorlevel%
rc /nologo /fo "%out%\japlus.res" japlus.rc
if errorlevel 1 exit /b %errorlevel%
popd
pushd "%out%"
set "nasm=%root%\source\third_party\nasm\nasm.exe"
set "support=%root%\source\third_party\SR\SR\x86-support"
"%nasm%" -f win32 -o startup.obj "%src%\startup.asm"
if errorlevel 1 exit /b %errorlevel%
for %%F in (asm_int asm_inout asm_movmem) do (
  "%nasm%" -f win32 -o %%F.obj "%support%\%%F.asm"
  if errorlevel 1 exit /b 1
)
link /nologo /machine:x86 /subsystem:windows /entry:mainCRTStartup /base:0x10000000 /safeseh:no /section:cseg01,ERW /map:ja-host.map /out:ja-host.exe %hostObjects% japlus.res startup.obj asm_int.obj asm_inout.obj asm_movmem.obj ja.obj user32.lib gdi32.lib winmm.lib ole32.lib uuid.lib "%adlmidilib%\ADLMIDI.lib"
if errorlevel 1 exit /b %errorlevel%
copy /y "%adlmidilib%\ADLMIDI.dll" "ADLMIDI.dll" >nul
exit /b %errorlevel%

:addHostSource
set "hostSources=%hostSources% %~1"
set "hostObjects=%hostObjects% %~n1.obj"
exit /b 0
