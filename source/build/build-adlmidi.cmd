@echo off
setlocal
rem Builds libADLMIDI (source\third_party\libADLMIDI) as a 32-bit DLL into temp\out\adlmidi\Release, with the
rem options of the build in use since 2026-11-28 (shared, not static, Win32; emulators Nuked OPL3 and YMFM only).
for %%I in ("%~dp0..\..") do set "root=%%~fI"
cmake -S "%root%\source\third_party\libADLMIDI" -B "%root%\temp\out\adlmidi" -A Win32 -DlibADLMIDI_SHARED=ON -DlibADLMIDI_STATIC=OFF -DUSE_DOSBOX_EMULATOR=OFF -DUSE_ESFMU_EMULATOR=OFF -DUSE_JAVA_EMULATOR=OFF -DUSE_MAME_EMULATOR=OFF -DUSE_OPAL_EMULATOR=OFF
if errorlevel 1 exit /b %errorlevel%
cmake --build "%root%\temp\out\adlmidi" --config Release
exit /b %errorlevel%