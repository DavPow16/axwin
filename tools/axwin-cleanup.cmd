@echo off
rem axwin-cleanup.cmd - remove every axwin test driver (axhello, axbringup,
rem axscan, axwin) from Windows XP and later. Run as an administrator,
rem AFTER uninstalling the devices in Device Manager. Reboot afterwards.

echo Stopping and deleting services...
for %%s in (axhello axbringup axscan axwin) do (
  sc stop %%s >nul 2>&1
  sc delete %%s >nul 2>&1 && echo   service %%s deleted
)

echo Deleting driver files...
for %%s in (axhello axbringup axscan axwin) do (
  if exist "%SystemRoot%\System32\drivers\%%s.sys" (
    del /f /q "%SystemRoot%\System32\drivers\%%s.sys" && echo   %%s.sys deleted
  )
)
if exist "%SystemRoot%\System32\drivers\axwin\" (
  rmdir /s /q "%SystemRoot%\System32\drivers\axwin" && echo   firmware folder deleted
)

echo Removing the copied INFs, so Windows cannot reinstall them on its own...
for /f "delims=" %%f in ('findstr /m /i "axhello axbringup axscan axwin" "%SystemRoot%\inf\oem*.inf" 2^>nul') do (
  echo   %%f
  del /f /q "%%f"
  if exist "%%~dpnf.pnf" del /f /q "%%~dpnf.pnf"
)

echo.
echo Done. Reboot before installing the new driver.
pause
