@echo off
setlocal
rem Stage 1 ptrofs: links jall-ptrofs.exe = host-ptrofs.c + glue-ptrofs.c + SR llasm-support (PTROFS_64BIT) + ja-ptrofs.obj.
rem Linked with ASLR (/dynamicbase /highentropyva /largeaddressaware): the image and the guest window lie above 4 GB.
set "here=%~dp0"
set "support=D:\Projects\GIT\Other\JaggedAlliance\.claude\worktrees\jagged-alliance-portable-conversion-51e586\third_party\SR\SR\llasm-support"
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
pushd "%here%build"
set "map=/Dguest_keys=loc_9B64A /Dguest_key_read=loc_9B69C /Dguest_key_write=loc_9B69D /Dguest_key_count=loc_9B69E /Dguest_intro_skip=loc_95DC4 /Dguest_tile_code=loc_A8C48 /Dguest_current_sector=loc_22A039 /Dguest_sector_quest_items=loc_222C12 /Dguest_sprintf=ll_dummy_sprintf /Dguest_remap_rect=ll_dummy_remap"
set "ptr=/DPTROFS_64BIT /Dnullptr=0"
cl /nologo /W3 /O2 /MT /std:c11 /D_CRT_SECURE_NO_WARNINGS %map% /c "%here%host\host-ptrofs.c" /Fohost-ptrofs.obj || exit /b 1
cl /nologo /W3 /O2 /MT /std:c11 /D_CRT_SECURE_NO_WARNINGS %ptr% /I "%support%" /c "%here%host\glue-ptrofs.c" /Foglue-ptrofs.obj || exit /b 1
cl /nologo /W1 /O2 /MT /std:c11 /D_CRT_SECURE_NO_WARNINGS %ptr% /I "%support%" /c "%support%\llasm_cmps.c" "%support%\llasm_divide.c" "%support%\llasm_float.c" "%support%\llasm_inout.c" "%support%\llasm_int.c" "%support%\llasm_movmem.c" "%support%\llasm_movs.c" "%support%\llasm_pushx.c" "%support%\llasm_scas.c" "%support%\llasm_stos.c" || exit /b 1
link /nologo /machine:x64 /subsystem:console /dynamicbase /highentropyva /largeaddressaware /map:jall-ptrofs.map /out:jall-ptrofs.exe host-ptrofs.obj glue-ptrofs.obj llasm_*.obj ja-ptrofs.obj user32.lib || exit /b 1
exit /b 0
