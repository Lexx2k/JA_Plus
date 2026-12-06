@echo off
setlocal
rem Stage 1: links the llasm micro-benchmark (x86-64 Windows, direct pointers, image below 2 GB).
set "here=%~dp0"
set "support=D:\Projects\GIT\Other\JaggedAlliance\.claude\worktrees\jagged-alliance-portable-conversion-51e586\third_party\SR\SR\llasm-support"
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
pushd "%here%"
clang --target=x86_64-pc-windows-msvc -O2 -D_CRT_SECURE_NO_WARNINGS -I "%support%" -c harness.c -o harness.obj || exit /b 1
clang --target=x86_64-pc-windows-msvc -O2 -c stubs.c -o stubs.obj || exit /b 1
for %%V in (check nocheck) do (
  link /nologo /machine:x64 /subsystem:console /base:0x10000000 /fixed /dynamicbase:no /largeaddressaware:no /out:bench-llasm-%%V.exe harness.obj stubs.obj %%V\out\ja-bench.obj libcmt.lib libucrt.lib libvcruntime.lib kernel32.lib || exit /b 1
)
exit /b 0
