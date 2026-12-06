@echo off
setlocal
rem Stage 1: 32-bit twin of ja64.exe (same C host) for the speed comparison.
set "here=%~dp0"
set "root=D:\Projects\GIT\Other\JaggedAlliance\.claude\worktrees\jagged-alliance-portable-conversion-51e586"
set "nasm=%root%\third_party\nasm\nasm.exe"
set "support=%root%\third_party\SR\SR\x86-support"
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvarsamd64_x86.bat" >nul
pushd "%here%build"
cl /nologo /W3 /O2 /MT /std:c11 /D_CRT_SECURE_NO_WARNINGS /DX86_InterruptProcedure=X86_InterruptProcedureImpl /DX86_InPortProcedure=X86_InPortProcedureImpl /DX86_OutPortProcedure=X86_OutPortProcedureImpl /DX86_ReadMemProcedure=X86_ReadMemProcedureImpl /DX86_WriteMemProcedure=X86_WriteMemProcedureImpl /c "%here%..\x64\host\host64.c"
if errorlevel 1 exit /b %errorlevel%
"%nasm%" -f win32 -o startup32.obj "%here%host\startup32.asm"
if errorlevel 1 exit /b %errorlevel%
for %%F in (asm_int asm_inout asm_movmem) do (
  "%nasm%" -f win32 -o %%F.obj "%support%\%%F.asm"
  if errorlevel 1 exit /b 1
)
link /nologo /machine:x86 /subsystem:console /base:0x10000000 /safeseh:no /section:cseg01,ERW /map:ja32-nocheck.map /out:ja32-nocheck.exe host64.obj startup32.obj asm_int.obj asm_inout.obj asm_movmem.obj ja-nocheck.obj user32.lib
exit /b %errorlevel%
