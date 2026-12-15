#!/usr/bin/env bash
set -e

echo "=== Instalador do Buddy da Maria Clara para Raspberry Pi 4 ==="

# 1. Dependencias basicas (Serial + Audio para voz na caixinha de som)
sudo apt-get update
sudo apt-get install -y python3-serial python3-pip mpg123 espeak-ng curl

# 2. Voz natural em portugues (edge-tts) - opcional, usa fallback espeak-ng se offline
pip3 install --break-system-packages edge-tts || true

# 3. Permissao para acessar a porta USB (/dev/ttyUSB0) do ESP32-S3
sudo usermod -aG dialout "$USER"

# 4. Instalar Ollama + modelo leve ideal para Raspberry Pi 4 (4GB RAM)
if ! command -v ollama >/dev/null 2>&1; then
  echo "Instalando Ollama..."
  curl -fsSL https://ollama.com/install.sh | sh
fi

echo "Baixando modelo leve qwen2.5:1.5b (~1 GB, ideal para 4 GB RAM)..."
ollama pull qwen2.5:1.5b

# 5. Criar servico systemd para iniciar automaticamente ao ligar o Raspberry Pi
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
USER_UID="$(id -u)"
sudo tee /etc/systemd/system/buddy-maria-clara.service >/dev/null <<EOF
[Unit]
Description=Buddy da Maria Clara (ESP32-S3 + Chat IA)
After=network-online.target ollama.service

[Service]
User=$USER
WorkingDirectory=$SCRIPT_DIR
Environment=XDG_RUNTIME_DIR=/run/user/$USER_UID
Environment=DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/$USER_UID/bus
ExecStart=/usr/bin/python3 $SCRIPT_DIR/buddy_pi.py
Restart=always
RestartSec=3
# Opcional: se quiser usar Gemini API na nuvem (respostas em ~1s), descomente abaixo:
# Environment=GEMINI_API_KEY=SUA_CHAVE_AQUI

[Install]
WantedBy=multi-user.target
EOF

sudo systemctl daemon-reload
sudo systemctl enable --now buddy-maria-clara.service

IP=$(hostname -I | awk '{print $1}')
echo ""
echo "=== PRONTO! ==="
echo "Conecte o ESP32-S3 (porta USB2) na USB do Raspberry Pi."
echo "Abra no celular (mesmo Wi-Fi): http://${IP}:8765"
echo "Dica: reinicie o Pi uma vez ('sudo reboot') para ativar a permissao 'dialout'."
