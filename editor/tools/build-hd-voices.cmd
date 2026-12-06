@echo off
setlocal
set "VENV=%APPDATA%\VoiceStudio\runtime\project\.venv"
if not exist "%VENV%\Scripts\python.exe" (
  echo VoiceStudio's Python runtime was not found.
  exit /b 1
)
set "PATH=%VENV%\Lib\site-packages\cudnn8_compat\nvidia\cudnn\bin;%PATH%"
if not defined HF_HUB_CACHE set "HF_HUB_CACHE=%LOCALAPPDATA%\OmniVoice\hf_cache"
set HF_HUB_OFFLINE=1
set PYTHONIOENCODING=utf-8
"%VENV%\Scripts\python.exe" -I "%~dp0build-hd-voices.py" %*
exit /b %errorlevel%
