@echo off
setlocal EnableExtensions DisableDelayedExpansion
rem Installs the ExoCBF mod for Exoracer. Double-click, or: install-windows.bat uninstall
cd /d "%~dp0"
set "STEAM="
set "GAME="
for /f "tokens=2,*" %%A in ('reg query "HKCU\Software\Valve\Steam" /v SteamPath 2^>nul ^| find "SteamPath"') do set "STEAM=%%B"
if not defined STEAM for /f "tokens=2,*" %%A in ('reg query "HKLM\SOFTWARE\WOW6432Node\Valve\Steam" /v InstallPath 2^>nul ^| find "InstallPath"') do set "STEAM=%%B"
if not defined STEAM set "STEAM=C:\Program Files (x86)\Steam"
set "STEAM=%STEAM:/=\%"
call :try "%STEAM%"
if exist "%STEAM%\steamapps\libraryfolders.vdf" for /f "usebackq tokens=1,*" %%A in ("%STEAM%\steamapps\libraryfolders.vdf") do if "%%~A"=="path" call :try %%B
if not defined GAME (
  echo Exoracer was not found in your Steam libraries.
  goto fail
)
echo Game: %GAME%
tasklist /fi "imagename eq Exoracer.exe" 2>nul | find /i "Exoracer.exe" >nul
if not errorlevel 1 (
  echo Close Exoracer first.
  goto fail
)
if /i "%~1"=="uninstall" (
  del /q "%GAME%\version.dll" 2>nul
  del /q "%GAME%\version.dll.old" "%GAME%\version.dll.new" 2>nul
  del /q "%GAME%\cbf.log" 2>nul
  echo ExoCBF removed. Your settings stay in cbf.ini in the game folder.
  goto done
)
if not exist version.dll (
  echo version.dll is missing. Unpack the whole zip first, then run this file from the unpacked folder.
  goto fail
)
if not exist "%GAME%\version.dll" goto copy
find "ExoCBF" "%GAME%\version.dll" >nul
if errorlevel 1 (
  echo Another mod already uses version.dll in the game folder.
  goto fail
)
:copy
copy /y version.dll "%GAME%\version.dll" >nul
if errorlevel 1 (
  echo Could not copy the file into the game folder.
  goto fail
)
if not exist "%GAME%\cbf.ini" copy cbf.ini "%GAME%\cbf.ini" >nul
echo.
echo ExoCBF is installed. Start Exoracer from Steam as usual. F8 turns CBF on and off.
goto done
:try
if defined GAME exit /b 0
set "P=%~1"
set "P=%P:\\=\%"
if exist "%P%\steamapps\common\Exoracer\Exoracer.exe" set "GAME=%P%\steamapps\common\Exoracer"
exit /b 0
:fail
echo Nothing was installed.
if not defined EXOCBF_NOPAUSE pause
exit /b 1
:done
if not defined EXOCBF_NOPAUSE pause
exit /b 0
