@echo off
rem Speaks game\data\voices\generated-lines.json with SYNTHETIC clones of the Deadly Games mercs' voices.
rem   generate-voice-lines.cmd [--merc 67,74] [--only "aim 5,day 11"] [--force] [--takes 4] [--reselect] [--names] [--dry]
rem   generate-voice-lines.cmd --custom [--recheck | --force] for the merc creator
rem Needs VoiceStudio installed with its Python runtime and the OmniVoice model downloaded (both are on this PC);
rem works offline. See the header of generate-voice-lines.py for what it does.
setlocal
set "PY=%APPDATA%\VoiceStudio\runtime\project\.venv\Scripts\python.exe"
if not exist "%PY%" (
  echo VoiceStudio's Python was not found at %PY%
  exit /b 1
)
if not defined HF_HUB_CACHE set "HF_HUB_CACHE=%LOCALAPPDATA%\OmniVoice\hf_cache"
set HF_HUB_OFFLINE=1
set PYTHONIOENCODING=utf-8
"%PY%" -I "%~dp0generate-voice-lines.py" %*
