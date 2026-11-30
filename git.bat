
@echo off
cd /d "%USERPROFILE%"
title BrowseOS - Commit + Push

echo ==============================
echo     BrowseOS Git Upload
echo ==============================
echo.

wsl -d Ubuntu -- bash -lc "cd ~/BrowseOS-base && git add -A && (git diff --cached --quiet || git commit -m 'Auto commit') && git push origin HEAD:trunk"

if errorlevel 1 (
    echo.
    echo [HATA] Git islemi basarisiz!
) else (
    echo.
    echo [BASARILI] Commit + Push tamamlandi!
)

echo.
pause
