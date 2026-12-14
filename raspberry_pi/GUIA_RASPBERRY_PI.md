# 🍓 Guia: Rodando o Buddy da Maria Clara no Raspberry Pi 4 (4 GB)

Este guia transforma o seu **Raspberry Pi 4** na "base inteligente" do Buddy — funcionando sem precisar do PC, acessível pelo **celular no Wi-Fi** e com **voz em português** se você ligar uma caixinha de som (P2 ou Bluetooth) no Pi!

---

## 📋 O que você vai precisar
1. **Raspberry Pi 4 (4 GB)** com **Raspberry Pi OS 64-bit** (recomendado 64-bit para o Ollama rodar!) conectado no Wi-Fi da casa.
2. O seu **ESP32-S3 Buddy** (já gravado na v4.0) conectado em uma porta **USB do Raspberry Pi** (pelo cabo USB-C na porta **USB2** do ESP32, a mais perto da tela).
3. *(Opcional)* Qualquer **caixinha de som P2 ou Bluetooth** ligada no Raspberry Pi para o Buddy falar em voz alta!

---

## 🚀 Passo a passo no Raspberry Pi

### 1. Copie esta pasta (`raspberry_pi`) para o Raspberry Pi
Você pode copiar usando um pen drive ou via `scp` pelo PowerShell do Windows (trocando `usuario` e `IP_DO_PI` pelos do seu Raspberry Pi):

```powershell
scp -r "C:\Users\marce\.gemini\antigravity\scratch\buddy-maria-clara\raspberry_pi" usuario@IP_DO_PI:~/buddy
```

### 2. Rode o instalador automático no Raspberry Pi
Abra o terminal no Raspberry Pi (ou via SSH) e execute:

```bash
cd ~/buddy
chmod +x instalar_pi.sh
./instalar_pi.sh
```

O script faz tudo sozinho:
- Instala `python3-serial`, `mpg123`, `espeak-ng` e `edge-tts` (voz natural em português!).
- Dá permissão de acesso à porta USB (`/dev/ttyUSB0`).
- Instala o **Ollama** e baixa o modelo leve **`qwen2.5:1.5b`** (~1 GB, cabe certinho nos 4 GB de RAM!).
- Configura o serviço `buddy-maria-clara` para **iniciar automaticamente toda vez que o Pi ligar na tomada**.

### 3. Reinicie o Raspberry Pi uma vez
```bash
sudo reboot
```

### 4. Abra no celular ou tablet! 📱
Depois que o Raspberry Pi ligar (com o ESP32-S3 conectado na USB):
1. Descubra o IP do Pi (ex.: `192.168.1.50` — ou tente `http://raspberrypi.local:8765`).
2. Abra no navegador do celular: **`http://IP_DO_PI:8765`**
3. Você pode até adicionar esse link na **Tela Inicial do celular** como um aplicativo!

---

## ⚡ Dica Extra: Respostas em 1 segundo com Gemini API (opcional)
O modelo local `qwen2.5:1.5b` funciona 100% offline no Pi 4 (~4 a 8 segundos por resposta). Se quiser respostas ainda mais rápidas (~1 segundo) usando a nuvem:
1. Edite o serviço:
   ```bash
   sudo nano /etc/systemd/system/buddy-maria-clara.service
   ```
2. Descomente a linha `Environment=GEMINI_API_KEY=...` e coloque sua chave gratuita do Google AI Studio.
3. Recarregue o serviço:
   ```bash
   sudo systemctl daemon-reload && sudo systemctl restart buddy-maria-clara
   ```

---

## 🛠️ Comandos úteis no Raspberry Pi
- Ver se o Buddy está rodando: `sudo systemctl status buddy-maria-clara`
- Ver logs ao vivo: `journalctl -u buddy-maria-clara -f`
- Trocar modelo local no Ollama (ex.: experimentar `gemma3:1b` ou `llama3.2:1b`):
  ```bash
  ollama pull gemma3:1b
  ```
  (Ele aparece automaticamente na lista do chat no celular!)
