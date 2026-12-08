@echo off
cd /d "%~dp0"
echo Dang khoi dong Demo 3D Cong Vien Thong Minh tai http://localhost:8090 ...
start "" "http://localhost:8090"
python -m http.server 8090
