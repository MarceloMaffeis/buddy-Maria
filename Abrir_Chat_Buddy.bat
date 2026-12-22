@echo off
setlocal
title Buddy da Maria Clara - Chat IA com Voz (PC)
cd /d "%~dp0"

echo ==================================================
echo   Buddy da Maria Clara - Chat IA com Voz (Ollama)
echo ==================================================
echo.

set "PY_EXE="
if exist "%~dp0.venv\Scripts\python.exe" set "PY_EXE=%~dp0.venv\Scripts\python.exe"
if not defined PY_EXE if exist "C:\Users\marce\.gemini\antigravity\scratch\esp32-s3-tft\.venv\Scripts\python.exe" set "PY_EXE=C:\Users\marce\.gemini\antigravity\scratch\esp32-s3-tft\.venv\Scripts\python.exe"

if not defined PY_EXE (
    echo Preparando ambiente Python local na primeira execucao...
    python -m venv "%~dp0.venv"
    if errorlevel 1 (
        echo ERRO: Python nao encontrado! Instale o Python 3 em https://python.org
        pause
        exit /b 1
    )
    set "PY_EXE=%~dp0.venv\Scripts\python.exe"
    "%~dp0.venv\Scripts\python.exe" -m pip install --upgrade pyserial edge-tts
)

tasklist /FI "IMAGENAME eq ollama.exe" 2>NUL | find /I "ollama.exe" >NUL
if errorlevel 1 (
    if exist "%LOCALAPPDATA%\Programs\Ollama\ollama app.exe" (
        echo Iniciando Ollama em segundo plano...
        start "" "%LOCALAPPDATA%\Programs\Ollama\ollama app.exe"
        timeout /t 3 /nobreak >NUL
    )
)

echo 1. Conecte o Buddy no cabo USB (porta USB2)
echo 2. O navegador vai abrir automaticamente em http://127.0.0.1:8765
echo 3. Deixe esta janela aberta enquanto conversa com a Buddy.
echo.
"%PY_EXE%" "%~dp0buddy_chat.py" --open
pause
