@echo off
setlocal
rem Stage 1: links jall.exe = host64.c (x64 experiment host, unchanged) + glue.c + SR llasm-support + the llasm-built game.
set "here=%~dp0"
set "S=%here%.."
set "support=D:\Projects\GIT\Other\JaggedAlliance\.claude\worktrees\jagged-alliance-portable-conversion-51e586\third_party\SR\SR\llasm-support"
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
pushd "%here%build"
set "map=/Dguest_keys=loc_9B64A /Dguest_key_read=loc_9B69C /Dguest_key_write=loc_9B69D /Dguest_key_count=loc_9B69E /Dguest_intro_skip=loc_95DC4 /Dguest_tile_code=loc_A8C48 /Dguest_current_sector=loc_22A039 /Dguest_sector_quest_items=loc_222C12 /Dguest_sprintf=ll_dummy_sprintf /Dguest_remap_rect=ll_dummy_remap"
cl /nologo /W3 /O2 /MT /std:c11 /D_CRT_SECURE_NO_WARNINGS %map% /c "%S%\x64\host\host64.c" /Fohost64.obj || exit /b 1
cl /nologo /W3 /O2 /MT /std:c11 /D_CRT_SECURE_NO_WARNINGS /I "%support%" /c "%here%glue.c" /Foglue.obj || exit /b 1
cl /nologo /W1 /O2 /MT /std:c11 /D_CRT_SECURE_NO_WARNINGS /I "%support%" /c "%support%\llasm_cmps.c" "%support%\llasm_divide.c" "%support%\llasm_float.c" "%support%\llasm_inout.c" "%support%\llasm_int.c" "%support%\llasm_movmem.c" "%support%\llasm_movs.c" "%support%\llasm_pushx.c" "%support%\llasm_scas.c" "%support%\llasm_stos.c" || exit /b 1
link /nologo /machine:x64 /subsystem:console /base:0x10000000 /fixed /dynamicbase:no /largeaddressaware:no /map:jall.map /out:jall.exe host64.obj glue.obj llasm_*.obj ja-llasm.obj user32.lib || exit /b 1
exit /b 0
