@echo off
chcp 65001 >nul
echo ========================================================================
echo   MO DUONG HAM CLOUDFLARE TUNNEL CHO NODE-RED DASHBOARD (CONG 1880)
echo   - Tai khoan dang nhap Dashboard / Editor: KMA / dt7b
echo   - Khi thay link https://....trycloudflare.com, them /dashboard o cuoi
echo   - Bam Ctrl + C de tat link cong khai ngay khi demo xong!
echo ========================================================================
echo.
"C:\Program Files (x86)\cloudflared\cloudflared.exe" tunnel --url http://127.0.0.1:1880
pause
