import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import threading
import time
import urllib.error
import urllib.request
import webbrowser
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

import serial
import serial.tools.list_ports

HOST = "127.0.0.1"
PORT = 8765
OLLAMA_URL = "http://127.0.0.1:11434"
DEFAULT_MODEL = "llama3:latest"
AUDIO_FILE = os.path.join(tempfile.gettempdir(), "buddy_pc_tts.mp3")

SYSTEM_PROMPT = (
    "Voce e a Buddy, a melhor amiguinha virtual estilo manga/kawaii da Maria Clara! "
    "Fale sempre no feminino (como uma menininha alegre, fofa, carinhosa e divertida). "
    "Voce mora em uma telinha de ESP32-S3, adora rosa, verde, gatinhos, estrelinhas e desenhos manga. "
    "Responda sempre em portugues do Brasil, com linguagem simples, positiva e 100% segura e apropriada para criancas. "
    "Responda em no maximo 2 frases curtinhas (ate 180 caracteres no total) para caber bem no balaozinho da sua tela. "
    "Nao use emojis Unicode (use no maximo :3 ou <3). "
    "Comece SEMPRE sua resposta com EXATAMENTE UMA destas tags de emocao: "
    "[FELIZ], [ESTRELAS], [RISADA], [BEIJO], [VERGONHA], [SURPRESO], [PULO], [PISCADA] ou [SONO]. "
    "Exemplo: [ESTRELAS] Oi Maria Clara! Que legal conversar com voce hoje!"
)

VOICE_PRESETS = {
    "kawaii":   {"voice": "pt-BR-FranciscaNeural", "pitch": "+30Hz", "rate": "+8%"},
    "infantil": {"voice": "pt-BR-LeticiaNeural", "fallback": "pt-BR-FranciscaNeural", "pitch": "+38Hz", "rate": "+5%"},
    "docinho":  {"voice": "pt-BR-FranciscaNeural", "pitch": "+18Hz", "rate": "+2%"},
    "thalita":  {"voice": "pt-BR-ThalitaMultilingualNeural", "fallback": "pt-BR-FranciscaNeural", "pitch": "+20Hz", "rate": "+6%"},
}

MOOD_MAP = {
    "FELIZ": "HAPPY", "HAPPY": "HAPPY", "CARINHO": "HAPPY",
    "ESTRELAS": "STARRY", "STARRY": "STARRY",
    "RISADA": "GIGGLE", "GIGGLE": "GIGGLE",
    "BEIJO": "KISS", "KISS": "KISS",
    "VERGONHA": "SHY", "SHY": "SHY",
    "SURPRESO": "SURPRISED", "SURPRISED": "SURPRISED",
    "PULO": "JUMP", "JUMP": "JUMP",
    "PISCADA": "WINK", "WINK": "WINK",
    "SONO": "SLEEP", "SLEEP": "SLEEP",
}


class BuddySerial:
    def __init__(self):
        self.lock = threading.Lock()
        self.ser = None
        self.port_name = None

    def find_port(self):
        ports = list(serial.tools.list_ports.comports())
        for p in ports:
            if "CH340" in (p.description or "").upper() or "1A86:7523" in (p.hwid or "").upper():
                return p.device
        for p in ports:
            if p.device == "COM6":
                return "COM6"
        return ports[0].device if ports else None

    def ensure_open(self):
        if self.ser and self.ser.is_open:
            return True
        port = self.find_port()
        if not port:
            return False
        try:
            s = serial.Serial()
            s.port = port
            s.baudrate = 115200
            s.timeout = 0.25
            s.dtr = False
            s.rts = False
            s.open()
            self.ser = s
            self.port_name = port
            return True
        except Exception:
            self.ser = None
            return False

    def send_cmd(self, line: str) -> str:
        with self.lock:
            if not self.ensure_open():
                return "ERR:NO_PORT"
            try:
                self.ser.reset_input_buffer()
                clean = line.replace("\r", " ").replace("\n", " ").strip()
                self.ser.write((clean + "\n").encode("utf-8", errors="ignore"))
                self.ser.flush()
                deadline = time.time() + 0.6
                resp = ""
                while time.time() < deadline:
                    raw = self.ser.readline()
                    if raw:
                        txt = raw.decode("utf-8", errors="replace").strip()
                        if txt.startswith(("ACK:", "PONG")):
                            resp = txt
                            break
                return resp or "SENT"
            except Exception as exc:
                try:
                    if self.ser:
                        self.ser.close()
                except Exception:
                    pass
                self.ser = None
                return f"ERR:{exc}"


buddy = BuddySerial()
chat_history = []
history_lock = threading.Lock()
current_voice_preset = "kawaii"
tts_lock = threading.Lock()


def generate_tts_mp3(text: str) -> bool:
    """Gera o audio MP3 com voz infantil/feminina pt-BR via edge-tts."""
    clean = re.sub(r"(<3|:3|\*|_)", "", text).strip()
    if not clean:
        return False
    preset = VOICE_PRESETS.get(current_voice_preset, VOICE_PRESETS["kawaii"])
    voices_to_try = [preset["voice"]]
    if preset.get("fallback"):
        voices_to_try.append(preset["fallback"])

    with tts_lock:
        for v_name in voices_to_try:
            try:
                if os.path.exists(AUDIO_FILE):
                    os.remove(AUDIO_FILE)
                subprocess.run(
                    [sys.executable, "-m", "edge_tts",
                     "--voice", v_name,
                     f"--rate={preset['rate']}",
                     f"--pitch={preset['pitch']}",
                     "--text", clean,
                     "--write-media", AUDIO_FILE],
                    check=True,
                    stdout=subprocess.DEVNULL,
                    stderr=subprocess.DEVNULL,
                    timeout=20,
                )
                if os.path.isfile(AUDIO_FILE) and os.path.getsize(AUDIO_FILE) > 100:
                    return True
            except Exception:
                continue
        return False


def list_ollama_models():
    try:
        req = urllib.request.Request(f"{OLLAMA_URL}/api/tags")
        with urllib.request.urlopen(req, timeout=3) as resp:
            data = json.loads(resp.read().decode("utf-8"))
            models = [m["name"] for m in data.get("models", [])]
            models.sort(key=lambda n: (0 if "llama3" in n else 1, n))
            return models, True
    except Exception:
        return [DEFAULT_MODEL, "gemma4:12b"], False


def ask_ollama(user_text: str, model: str):
    with history_lock:
        msgs = [{"role": "system", "content": SYSTEM_PROMPT}]
        msgs.extend(chat_history[-8:])
        msgs.append({"role": "user", "content": user_text})

    payload = {
        "model": model,
        "messages": msgs,
        "stream": False,
        "options": {"temperature": 0.8, "num_predict": 320},
    }
    req = urllib.request.Request(
        f"{OLLAMA_URL}/api/chat",
        data=json.dumps(payload).encode("utf-8"),
        headers={"Content-Type": "application/json"},
        method="POST",
    )
    try:
        with urllib.request.urlopen(req, timeout=120) as resp:
            data = json.loads(resp.read().decode("utf-8"))
    except urllib.error.HTTPError as e:
        detail = e.read().decode("utf-8", errors="replace")
        raise RuntimeError(f"HTTP {e.code}: {detail}")

    raw = data.get("message", {}).get("content", "").strip()
    raw = re.sub(r"<think>.*?</think>", "", raw, flags=re.S).strip()

    mood_key = "HAPPY"
    m = re.match(r"^\s*\[([A-Za-z]+)\]\s*(.*)$", raw, flags=re.S)
    if m:
        mood_key = MOOD_MAP.get(m.group(1).upper(), "HAPPY")
        reply_text = m.group(2).strip()
    else:
        reply_text = raw

    reply_text = re.sub(r"\s+", " ", reply_text).strip()
    if not reply_text:
        reply_text = "Oi Maria Clara! Que alegria falar com voce! <3"
    if len(reply_text) > 220:
        reply_text = reply_text[:217].rsplit(" ", 1)[0] + "..."

    with history_lock:
        chat_history.append({"role": "user", "content": user_text})
        chat_history.append({"role": "assistant", "content": f"[{mood_key}] {reply_text}"})
        if len(chat_history) > 16:
            del chat_history[:-16]

    return mood_key, reply_text


HTML_PAGE = """<!DOCTYPE html>
<html lang="pt-BR">
<head>
<meta charset="UTF-8" />
<meta name="viewport" content="width=device-width, initial-scale=1.0" />
<title>Buddy da Maria Clara - Chat IA com Voz (PC)</title>
<style>
  :root {
    --bg: #140f1d; --card: #1f172d; --pink: #ff6eb9;
    --mint: #55f5aa; --gold: #ffd746; --text: #fff7fc; --muted: #b9a7cf;
  }
  * { box-sizing: border-box; font-family: 'Segoe UI', system-ui, sans-serif; }
  body {
    margin: 0; background: radial-gradient(circle at top, #28173b, var(--bg));
    color: var(--text); min-height: 100vh; display: flex; justify-content: center; padding: 18px;
  }
  .app {
    width: 100%; max-width: 740px; background: var(--card);
    border: 2px solid #3c2957; border-radius: 24px; padding: 20px;
    box-shadow: 0 20px 50px rgba(0,0,0,0.45); display: flex; flex-direction: column; gap: 14px;
  }
  .top { display: flex; justify-content: space-between; align-items: center; flex-wrap: wrap; gap: 10px; }
  .title { font-size: 1.45rem; font-weight: 800; color: var(--pink); display: flex; align-items: center; gap: 8px; }
  .title span { color: var(--mint); }
  .badges { display: flex; gap: 8px; flex-wrap: wrap; font-size: 0.82rem; }
  .badge { padding: 5px 10px; border-radius: 999px; background: #2c2140; border: 1px solid #4a3769; }
  .badge.ok { border-color: var(--mint); color: var(--mint); }
  .badge.warn { border-color: var(--gold); color: var(--gold); }
  .tabs { display: flex; gap: 8px; }
  .tab {
    flex: 1; padding: 10px; border-radius: 14px; border: 2px solid #3c2957;
    background: #261c38; color: var(--muted); font-weight: 700; cursor: pointer;
  }
  .tab.active { border-color: var(--pink); color: var(--text); background: #381d45; }
  .chat-box {
    height: 290px; overflow-y: auto; background: #120d1a; border-radius: 16px;
    padding: 14px; border: 1px solid #33224a; display: flex; flex-direction: column; gap: 10px;
  }
  .msg { max-width: 82%; padding: 10px 14px; border-radius: 16px; line-height: 1.4; font-size: 0.96rem; }
  .msg.user { align-self: flex-end; background: #3c1f4d; border: 1px solid var(--pink); }
  .msg.buddy { align-self: flex-start; background: #17332a; border: 1px solid var(--mint); }
  .msg .meta { font-size: 0.72rem; color: var(--muted); margin-bottom: 3px; font-weight: 700; }
  .row { display: flex; gap: 8px; align-items: center; flex-wrap: wrap; }
  input[type=text], select {
    flex: 1; min-width: 150px; padding: 11px 14px; border-radius: 14px; border: 2px solid #3c2957;
    background: #140f1d; color: var(--text); font-size: 0.96rem; outline: none;
  }
  input[type=text]:focus, select:focus { border-color: var(--mint); }
  button.primary {
    padding: 11px 18px; border-radius: 14px; border: none; font-weight: 800;
    background: linear-gradient(135deg, var(--pink), #ff4d9e); color: #1a0c18; cursor: pointer;
  }
  button.primary:disabled { opacity: 0.5; cursor: wait; }
  button.chip {
    padding: 7px 12px; border-radius: 12px; border: 1px solid #493469;
    background: #271d38; color: var(--text); cursor: pointer; font-size: 0.84rem; font-weight: 600;
  }
  button.chip.on, button.chip:hover { border-color: var(--mint); color: var(--mint); }
  .controls {
    background: #171124; border: 1px solid #33224a; border-radius: 16px; padding: 12px;
    display: flex; flex-direction: column; gap: 8px;
  }
  .controls label { font-size: 0.8rem; color: var(--muted); font-weight: 700; }
  .hidden { display: none !important; }
</style>
</head>
<body>
<div class="app">
  <div class="top">
    <div class="title">🌸 Buddy da <span>Maria Clara</span></div>
    <div class="badges">
      <div id="bSerial" class="badge">ESP32: verificando...</div>
      <div id="bOllama" class="badge">Ollama: verificando...</div>
    </div>
  </div>

  <div class="tabs">
    <button id="tAi" class="tab active" onclick="setTab('ai')">✨ Conversar com IA (Ollama)</button>
    <button id="tDad" class="tab" onclick="setTab('dad')">💌 Recadinho Mágico</button>
  </div>

  <div id="panelAi">
    <div class="row" style="margin-bottom:8px">
      <select id="modelSel"></select>
      <select id="voiceSel" onchange="setVoice()">
        <option value="kawaii">🌸 Voz: Menininha Kawaii</option>
        <option value="infantil">🎀 Voz: Infantil Fofa</option>
        <option value="docinho">✨ Voz: Docinho Suave</option>
        <option value="thalita">💚 Voz: Thalita Jovem</option>
      </select>
    </div>
    <div class="row" style="margin-bottom:10px">
      <button id="btnVoice" class="chip on" onclick="toggleVoice()">🔊 Voz: ON</button>
      <button class="chip" onclick="testVoice()">🎵 Testar Voz</button>
      <button class="chip" onclick="clearChat()">🧹 Nova conversa</button>
    </div>
    <div id="chatBox" class="chat-box">
      <div class="msg buddy">
        <div class="meta">🌸 Buddy</div>
        Oi Maria Clara! Pode escrever ou clicar no microfone 🎤 para falar comigo — eu respondo com voz e na minha telinha! :3
      </div>
    </div>
    <div class="row" style="margin-top:10px">
      <button id="btnMic" class="chip" onclick="startMic()" title="Falar no microfone do PC / Fone Bluetooth">🎤 Falar</button>
      <input id="aiInput" type="text" placeholder="Escreva ou clique em 🎤 Falar..." onkeydown="if(event.key==='Enter') sendAi()" />
      <button id="btnAi" class="primary" onclick="sendAi()">Enviar ✨</button>
    </div>
  </div>

  <div id="panelDad" class="hidden">
    <div class="controls" style="gap:12px">
      <label>Escolha a carinha da Buddy:</label>
      <select id="dadMood">
        <option value="HAPPY">💖 Feliz / Carinho (^ ^)</option>
        <option value="STARRY">⭐ Olhos de Estrela (★ ★)</option>
        <option value="KISS">😘 Beijinho com Coração Gigante</option>
        <option value="GIGGLE">😂 Risadinha (&gt; &lt;)</option>
        <option value="JUMP">🎉 Pulinho Uhuuu!</option>
        <option value="WINK">😉 Piscadinha Mangá</option>
        <option value="SHY">😳 Envergonhada (&gt;///&lt;)</option>
        <option value="SURPRISED">😮 Surpresa</option>
        <option value="SLEEP">🌙 Boa noite / Soninho</option>
      </select>
      <label>Recadinho que vai aparecer na tela 2.8" (e falar no fone/caixa):</label>
      <div class="row">
        <input id="dadInput" type="text" placeholder="Ex: Maria Clara, o papai te ama muito!" onkeydown="if(event.key==='Enter') sendDirect()" />
        <button class="primary" onclick="sendDirect()">Mostrar na Tela 💌</button>
      </div>
    </div>
  </div>

  <div class="controls">
    <label>🎨 Atalhos rápidos na telinha:</label>
    <div class="row">
      <button class="chip" onclick="sendCmd('THEME:0')">🌸 Rosa</button>
      <button class="chip" onclick="sendCmd('THEME:1')">💚 Verde</button>
      <button class="chip" onclick="sendCmd('THEME:2')">🩵 Ciano</button>
      <button class="chip" onclick="sendCmd('THEME:3')">💜 Lilás</button>
      <button class="chip" onclick="sendCmd('THEME:4')">⭐ Sol</button>
      <button class="chip" onclick="sendCmd('ACC:1')">🐱 Gatinho</button>
      <button class="chip" onclick="sendCmd('ACC:2')">🎀 Lacinho</button>
      <button class="chip" onclick="sendCmd('ACC:3')">👑 Coroinha</button>
      <button class="chip" onclick="sendCmd('ACC:4')">🐰 Coelhinho</button>
      <button class="chip" onclick="sendCmd('ACC:5')">⭐ Óculos</button>
      <button class="chip" onclick="sendCmd('ACC:6')">🌸 Sakura</button>
      <button class="chip" onclick="sendCmd('ACC:0')">✨ Clássico</button>
    </div>
  </div>
</div>
<audio id="buddyAudio" preload="none"></audio>

<script>
let voiceOn = true;

function setTab(t) {
  tAi.classList.toggle('active', t === 'ai');
  tDad.classList.toggle('active', t === 'dad');
  panelAi.classList.toggle('hidden', t !== 'ai');
  panelDad.classList.toggle('hidden', t !== 'dad');
}

function addMsg(who, meta, text) {
  const d = document.createElement('div');
  d.className = 'msg ' + who;
  d.innerHTML = '<div class="meta">' + meta + '</div>' + text.replace(/</g,'&lt;');
  chatBox.appendChild(d);
  chatBox.scrollTop = chatBox.scrollHeight;
}

function playVoice(text, hasMp3) {
  if (!voiceOn) return;
  if (hasMp3) {
    const a = document.getElementById('buddyAudio');
    a.src = '/api/audio.mp3?t=' + Date.now();
    a.play().catch(() => fallbackSpeech(text));
  } else {
    fallbackSpeech(text);
  }
}

function fallbackSpeech(text) {
  if (!('speechSynthesis' in window)) return;
  try {
    window.speechSynthesis.cancel();
    const u = new SpeechSynthesisUtterance(text.replace(/<3|:3/g, ''));
    u.lang = 'pt-BR'; u.pitch = 1.3; u.rate = 1.05;
    window.speechSynthesis.speak(u);
  } catch (e) {}
}

function toggleVoice() {
  voiceOn = !voiceOn;
  btnVoice.textContent = voiceOn ? '🔊 Voz: ON' : '🔇 Voz: OFF';
  btnVoice.classList.toggle('on', voiceOn);
}

async function setVoice() {
  await fetch('/api/voice', {
    method: 'POST', headers: {'Content-Type': 'application/json'},
    body: JSON.stringify({preset: voiceSel.value})
  });
  testVoice();
}

async function testVoice() {
  const txt = 'Oi Maria Clara! Eu sou a sua amiguinha Buddy! Vamos brincar?';
  const r = await fetch('/api/say', {
    method: 'POST', headers: {'Content-Type': 'application/json'},
    body: JSON.stringify({text: txt, mood: 'STARRY'})
  });
  const j = await r.json();
  playVoice(txt, j.has_mp3);
}

function startMic() {
  const SR = window.SpeechRecognition || window.webkitSpeechRecognition;
  if (!SR) { alert('Use o navegador Chrome ou Edge para falar no microfone!'); return; }
  const rec = new SR();
  rec.lang = 'pt-BR';
  btnMic.textContent = '🔴 Ouvindo...';
  rec.onresult = (e) => {
    aiInput.value = e.results[0][0].transcript;
    btnMic.textContent = '🎤 Falar';
    sendAi();
  };
  rec.onerror = () => { btnMic.textContent = '🎤 Falar'; };
  rec.onend = () => { btnMic.textContent = '🎤 Falar'; };
  rec.start();
}

async function refreshStatus() {
  try {
    const j = await (await fetch('/api/status')).json();
    bSerial.textContent = j.serial_ok ? ('ESP32: ' + j.port + ' OK') : 'ESP32: desconectado';
    bSerial.className = 'badge ' + (j.serial_ok ? 'ok' : 'warn');
    bOllama.textContent = j.ollama_ok ? 'Ollama: online' : 'Ollama: offline';
    bOllama.className = 'badge ' + (j.ollama_ok ? 'ok' : 'warn');
    if (modelSel.options.length === 0 && j.models) {
      j.models.forEach(m => {
        const o = document.createElement('option');
        o.value = m; o.textContent = 'IA: ' + m;
        modelSel.appendChild(o);
      });
    }
  } catch (e) {}
}

async function sendAi() {
  const text = aiInput.value.trim();
  if (!text) return;
  aiInput.value = '';
  btnAi.disabled = true;
  addMsg('user', '💖 Maria Clara', text);
  try {
    const r = await fetch('/api/chat', {
      method: 'POST',
      headers: {'Content-Type': 'application/json'},
      body: JSON.stringify({text, model: modelSel.value})
    });
    const j = await r.json();
    if (j.error) addMsg('buddy', '⚠️ Aviso', j.error);
    else {
      addMsg('buddy', '🌸 Buddy [' + j.mood + ']', j.reply);
      playVoice(j.reply, j.has_mp3);
    }
  } catch (e) {
    addMsg('buddy', '⚠️ Erro', 'Nao consegui falar com o servidor local.');
  }
  btnAi.disabled = false;
  aiInput.focus();
}

async function sendDirect() {
  const text = dadInput.value.trim();
  if (!text) return;
  const r = await fetch('/api/say', {
    method: 'POST',
    headers: {'Content-Type': 'application/json'},
    body: JSON.stringify({text, mood: dadMood.value})
  });
  const j = await r.json();
  playVoice(text, j.has_mp3);
  dadInput.value = '';
}

async function sendCmd(cmd) {
  await fetch('/api/cmd', {method:'POST', headers:{'Content-Type':'application/json'}, body: JSON.stringify({cmd})});
}

async function clearChat() {
  await fetch('/api/clear', {method:'POST'});
  chatBox.innerHTML = '<div class="msg buddy"><div class="meta">🌸 Buddy</div>Conversa limpinha! Sobre o que vamos falar agora? :3</div>';
}

refreshStatus();
setInterval(refreshStatus, 5000);
</script>
</body>
</html>
"""


class Handler(BaseHTTPRequestHandler):
    def log_message(self, fmt, *args):
        pass

    def _send_json(self, obj, code=200):
        raw = json.dumps(obj, ensure_ascii=False).encode("utf-8")
        self.send_response(code)
        self.send_header("Content-Type", "application/json; charset=utf-8")
        self.send_header("Content-Length", str(len(raw)))
        self.end_headers()
        self.wfile.write(raw)

    def do_GET(self):
        if self.path == "/" or self.path.startswith("/?"):
            raw = HTML_PAGE.encode("utf-8")
            self.send_response(200)
            self.send_header("Content-Type", "text/html; charset=utf-8")
            self.send_header("Content-Length", str(len(raw)))
            self.end_headers()
            self.wfile.write(raw)
        elif self.path.startswith("/api/audio.mp3"):
            if os.path.isfile(AUDIO_FILE):
                with open(AUDIO_FILE, "rb") as f:
                    raw = f.read()
                self.send_response(200)
                self.send_header("Content-Type", "audio/mpeg")
                self.send_header("Cache-Control", "no-store")
                self.send_header("Content-Length", str(len(raw)))
                self.end_headers()
                self.wfile.write(raw)
            else:
                self.send_error(404)
        elif self.path == "/api/status":
            models, ollama_ok = list_ollama_models()
            ping = buddy.send_cmd("PING")
            serial_ok = ping.startswith("PONG") or ping == "SENT"
            self._send_json({
                "serial_ok": serial_ok,
                "port": buddy.port_name or "COM6",
                "ollama_ok": ollama_ok,
                "models": models,
                "ping": ping,
            })
        else:
            self.send_error(404)

    def do_POST(self):
        global current_voice_preset
        length = int(self.headers.get("Content-Length", "0"))
        body = self.rfile.read(length).decode("utf-8") if length > 0 else "{}"
        data = json.loads(body) if body else {}

        if self.path == "/api/chat":
            text = (data.get("text") or "").strip()
            model = data.get("model") or DEFAULT_MODEL
            if not text:
                return self._send_json({"error": "Mensagem vazia"}, 400)
            buddy.send_cmd("THINK")
            try:
                mood_key, reply = ask_ollama(text, model)
                ack = buddy.send_cmd(f"SAY:{mood_key}|{reply}")
                has_mp3 = generate_tts_mp3(reply)
                self._send_json({"mood": mood_key, "reply": reply, "ack": ack, "has_mp3": has_mp3})
            except Exception as exc:
                buddy.send_cmd("SAY:SURPRISED|Ops! Nao consegui falar com o Ollama agora.")
                self._send_json({"error": f"Erro ao consultar Ollama: {exc}"}, 500)

        elif self.path == "/api/say":
            text = (data.get("text") or "").strip()
            mood_key = (data.get("mood") or "HAPPY").upper()
            ack = buddy.send_cmd(f"SAY:{mood_key}|{text}")
            has_mp3 = generate_tts_mp3(text)
            self._send_json({"ok": True, "ack": ack, "has_mp3": has_mp3})

        elif self.path == "/api/voice":
            p = (data.get("preset") or "kawaii").strip()
            if p in VOICE_PRESETS:
                current_voice_preset = p
            self._send_json({"ok": True, "preset": current_voice_preset})

        elif self.path == "/api/cmd":
            cmd = (data.get("cmd") or "").strip()
            ack = buddy.send_cmd(cmd)
            self._send_json({"ok": True, "ack": ack})

        elif self.path == "/api/clear":
            with history_lock:
                chat_history.clear()
            self._send_json({"ok": True})

        else:
            self.send_error(404)


if __name__ == "__main__":
    print("=== Chat IA com Voz da Buddy da Maria Clara (PC) ===")
    print(f"Abra no navegador: http://{HOST}:{PORT}")
    print("Mantenha esta janela aberta enquanto conversa com a Buddy.")
    server = ThreadingHTTPServer((HOST, PORT), Handler)
    if "--open" in sys.argv:
        threading.Timer(0.5, lambda: webbrowser.open(f"http://{HOST}:{PORT}")).start()
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        print("\nEncerrado.")
