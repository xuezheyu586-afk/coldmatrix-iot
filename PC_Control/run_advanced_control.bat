@echo off
chcp 65001 >nul
cd /d "%~dp0"
echo 手机首次访问失败时，请先以管理员身份运行 allow_mobile_access.bat
python advanced_pc_control.py
pause
