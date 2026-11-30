
@echo off
title BrowseOS - Git Auto Commit

echo ==============================
echo       BrowseOS Git Commit
echo ==============================
echo.

wsl -d Ubuntu -- bash -lc "cd ~/BrowseOS-base && git add -A && git commit -m 'Auto commit'"

if %errorlevel%==0 (
    echo.
    echo [BASARILI] Commit tamamlandi.
) else (
    echo.
    echo [HATA] Git islemi basarisiz.
)

echo.
pause
