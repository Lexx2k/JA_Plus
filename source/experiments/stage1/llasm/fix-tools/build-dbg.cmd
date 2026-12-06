@echo off
setlocal
rem stage1 fix: links ja64-dbg.exe and jall-dbg.exe with host64-dbg.c (dump instrumentation)
set "here=%~dp0"
set "S=%here%.."
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
pushd "%here%"
cl /nologo /W3 /O2 /MT /std:c11 /D_CRT_SECURE_NO_WARNINGS /c host64-dbg.c /Fohost64-dbg-x64.obj || exit /b 1
set "map=/Dguest_keys=loc_9B64A /Dguest_key_read=loc_9B69C /Dguest_key_write=loc_9B69D /Dguest_key_count=loc_9B69E /Dguest_intro_skip=loc_95DC4 /Dguest_tile_code=loc_A8C48 /Dguest_current_sector=loc_22A039 /Dguest_sector_quest_items=loc_222C12 /Dguest_sprintf=ll_dummy_sprintf /Dguest_remap_rect=ll_dummy_remap"
cl /nologo /W3 /O2 /MT /std:c11 /D_CRT_SECURE_NO_WARNINGS %map% /c host64-dbg.c /Fohost64-dbg-ll.obj || exit /b 1
set "X=%S%\x64\build"
link /nologo /machine:x64 /subsystem:console /base:0x10000000 /fixed /dynamicbase:no /largeaddressaware:no /section:cseg01,ERW /map:ja64-dbg.map /out:ja64-dbg.exe host64-dbg-x64.obj "%X%\startup64.obj" "%X%\asm_int.obj" "%X%\asm_inout.obj" "%X%\asm_movmem.obj" "%X%\ja.obj" user32.lib || exit /b 1
set "L=%LLB%"
if "%L%"=="" set "L=%S%\llasm-run\build"
link /nologo /machine:x64 /subsystem:console /base:0x10000000 /fixed /dynamicbase:no /largeaddressaware:no /map:jall-dbg.map /out:jall-dbg.exe host64-dbg-ll.obj "%L%\glue.obj" "%L%\llasm_*.obj" "%L%\ja-llasm.obj" user32.lib || exit /b 1
exit /b 0
