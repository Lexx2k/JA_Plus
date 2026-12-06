@echo off
rem Starts the Jagged Alliance editor. The game files are read into app\data\game-data.js and the
rem editor opens in its own window (Electron, installed once with "npm install" in the
rem desktop folder), where "Save to game" writes the data files in ..\game\data directly.
rem Without Electron the same page opens in the default browser, straight from disk: Chrome
rem and Edge save into the folder after asking for it once, Firefox hands the save over as a
rem download (see tools\Apply saved changes.cmd). No server is involved, and the installed game
rem is only read.
rem
rem   "Start Editor.cmd" [--browser] [--no-browser]
rem
rem Game folders: JA_INSTALL (default D:\Games\Jagged Alliance), JA_CD_ROOT (the extracted
rem disc, default ..\temp\disc; it supplies the item pictures),
rem JA_DG_INSTALL (Deadly Games, default D:\Games\Jagged Alliance - DG) and JA_DATA_DIR
rem (the data files, default ..\game\data).
setlocal
cd /d "%~dp0"
where node >nul 2>nul || (echo Node.js was not found on PATH. Install Node 18 or newer. & pause & exit /b 1)
rem A save handed over as a download (Firefox) is applied first, so the editor shows it.
node tools\apply-save.mjs
if /i "%~1"=="--browser" goto browser
if /i "%~1"=="--no-browser" goto browser
if not exist "desktop\node_modules\electron\dist\electron.exe" goto browser
rem The window reads the game files itself before it opens.
start "" "desktop\node_modules\electron\dist\electron.exe" desktop
exit /b 0

:browser
node tools\extract.mjs
if errorlevel 1 (pause & exit /b 1)
if /i "%~1"=="--no-browser" exit /b 0
start "" "%~dp0app\index.html"
