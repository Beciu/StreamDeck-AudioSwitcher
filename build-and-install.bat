@echo off
rem Builds the plugin, runs the tests, and installs it into Stream Deck.
rem Stream Deck is only closed once the build and tests succeeded, and is
rem always started again afterwards.
rem
rem Usage: build-and-install.bat [--build-only]

setlocal
cd /d "%~dp0"

set "CONFIG=RelWithDebInfo"
set "PLUGIN_DIR=%APPDATA%\Elgato\StreamDeck\Plugins\com.fredemmott.audiooutputswitch.sdPlugin"

if not exist "build\CMakeCache.txt" (
  echo === Configuring ===
  cmake -S . -B build -G "Visual Studio 17 2022" -A x64 || goto :failed
)

echo === Building ===
cmake --build build --config %CONFIG% --parallel || goto :failed

echo === Testing ===
"build\tests\%CONFIG%\device-matching-tests.exe" || goto :failed

if /i "%~1"=="--build-only" (
  echo Build OK, not installing.
  goto :done
)

echo === Closing Stream Deck ===
set "STREAMDECK_EXE="
for /f "usebackq delims=" %%P in (`powershell -NoProfile -Command "(Get-Process StreamDeck -ErrorAction SilentlyContinue | Select-Object -First 1).Path"`) do set "STREAMDECK_EXE=%%P"
if not defined STREAMDECK_EXE set "STREAMDECK_EXE=%ProgramFiles%\Elgato\StreamDeck\StreamDeck.exe"

taskkill /IM StreamDeck.exe /F >nul 2>&1
taskkill /IM sdaudioswitch.exe /F >nul 2>&1
rem Wait until the plugin process is gone, so its files can be replaced
for /l %%I in (1,1,20) do (
  tasklist /FI "IMAGENAME eq sdaudioswitch.exe" | find /i "sdaudioswitch.exe" >nul || goto :stopped
  timeout /t 1 /nobreak >nul
)
:stopped

echo === Installing ===
rem The old property inspector had files the new one no longer uses
if exist "%PLUGIN_DIR%\propertyinspector" rmdir /s /q "%PLUGIN_DIR%\propertyinspector"
cmake --install build --config %CONFIG%
set "INSTALL_RESULT=%ERRORLEVEL%"

echo === Starting Stream Deck ===
if exist "%STREAMDECK_EXE%" (
  start "" "%STREAMDECK_EXE%"
) else (
  echo Could not find Stream Deck at "%STREAMDECK_EXE%", please start it yourself.
)

if not "%INSTALL_RESULT%"=="0" goto :failed
echo.
echo Installed. Log: %APPDATA%\Elgato\StreamDeck\logs\com.fredemmott.audiooutputswitch0.log
goto :done

:failed
echo.
echo *** FAILED ***
pause
exit /b 1

:done
pause
exit /b 0
