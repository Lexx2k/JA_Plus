@echo off
setlocal
rem Stage 1 experiment: builds ja64-nocheck.exe (64-bit Windows) from build\ja.obj (see gen.sh) and host\.
set "here=%~dp0"
set "nasm=D:\Projects\GIT\Other\JaggedAlliance\.claude\worktrees\jagged-alliance-portable-conversion-51e586\third_party\nasm\nasm.exe"
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b %errorlevel%
pushd "%here%build"
cl /nologo /W3 /O2 /MT /std:c11 /D_CRT_SECURE_NO_WARNINGS /c "%here%host\host64.c"
if errorlevel 1 exit /b %errorlevel%
"%nasm%" -f win64 -I "%here%x64-support/" -o startup64.obj "%here%host\startup64.asm"
if errorlevel 1 exit /b %errorlevel%
for %%F in (asm_int asm_inout asm_movmem) do (
  "%nasm%" -f win64 -I "%here%x64-support/" -o %%F.obj "%here%x64-support\%%F.asm"
  if errorlevel 1 exit /b 1
)
link /nologo /machine:x64 /subsystem:console /base:0x10000000 /fixed /dynamicbase:no /largeaddressaware:no /section:cseg01,ERW /map:ja64-nocheck.map /out:ja64-nocheck.exe host64.obj startup64.obj asm_int.obj asm_inout.obj asm_movmem.obj ja-nocheck.obj user32.lib
exit /b %errorlevel%
