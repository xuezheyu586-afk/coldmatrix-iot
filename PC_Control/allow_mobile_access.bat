@echo off
chcp 65001 >nul
net session >nul 2>&1
if %errorlevel% neq 0 (
  powershell -NoProfile -Command "Start-Process -FilePath '%~f0' -Verb RunAs"
  exit /b
)
netsh advfirewall firewall add rule name="ColdMatrix PC Control 8765" dir=in action=allow protocol=TCP localport=8765 remoteip=LocalSubnet profile=any
echo.
echo 已允许同一局域网设备访问 TCP 8765。
pause
