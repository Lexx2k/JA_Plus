@echo off
rem Puts a save that the editor handed over as a download (ja-editor-save.json in Downloads)
rem into the game's data folder. Needed with browsers that cannot write folders (Firefox);
rem Chrome and Edge save directly. "Start Editor.cmd" does this too before it opens the editor.
setlocal
cd /d "%~dp0.."
where node >nul 2>nul || (echo Node.js was not found on PATH. Install Node 18 or newer. & pause & exit /b 1)
node tools\apply-save.mjs %*
pause
