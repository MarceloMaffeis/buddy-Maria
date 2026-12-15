#!/usr/bin/env python3
"""
Buddy da Maria Clara - Servidor para Raspberry Pi 4 (4GB)
- Acessivel pelo celular/tablet/PC na rede Wi-Fi (porta 8765)
- Conecta automaticamente no ESP32-S3 via USB (/dev/ttyUSB0 ou COM6)
- IA Local leve via Ollama (ex: qwen2.5:1.5b, gemma3:1b, llama3.2:1b)
  OU Gemini API na nuvem (basta definir GEMINI_API_KEY)
- Voz natural em portugues no fone/caixinha Bluetooth/P2 do Raspberry Pi (PipeWire/PulseAudio)
  E tambem direto no navegador/celular (via /api/audio.mp3)!
"""

import json
import os
import re
import shutil
import socket
import subprocess
import tempfile
import threading
import time
import urllib.error
import urllib.request
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

import serial
import serial.tools.list_ports

HOST = "0.0.0.0"
PORT = int(os.environ.get("BUDDY_PORT", "8765"))
OLLAMA_URL = os.environ.get("OLLAMA_URL", "http://127.0.0.1:11434")
DEFAULT_MODEL = os.environ.get("BUDDY_MODEL", "qwen2.5:1.5b")
GEMINI_API_KEY = os.environ.get("GEMINI_API_KEY", "").strip()
GEMINI_MODEL = os.environ.get("GEMINI_MODEL", "gemini-2.5-flash")
AUDIO_FILE = os.path.join(tempfile.gettempdir(), "buddy_tts.mp3")

SYSTEM_PROMPT = (
    "Voce e a Buddy, a melhor amiguinha virtual estilo manga/kawaii da Maria Clara! "
    "Fale sempre no feminino (como uma menininha alegre, fofa, carinhosa e divertida). "
    "Voce mora em uma telinha de ESP32-S3, adora rosa, verde, gatinhos, estrelinhas e desenhos manga. "
    "Responda sempre em portugues do Brasil, com linguagem simples, positiva e 100% segura para criancas. "
    "Responda em no maximo 2 frases curtinhas (ate 180 caracteres) para caber no balaozinho da sua tela. "
    "Nao use emojis Unicode (use no maximo :3 ou <3). "
    "Comece SEMPRE com EXATAMENTE UMA destas tags de emocao: "
    "[FELIZ], [ESTRELAS], [RISADA], [BEIJO], [VERGONHA], [SURPRESO], [PULO], [PISCADA] ou [SONO]."
)

VOICE_PRESETS = {
    "kawaii":  {"label": "🌸 Menininha Kawaii", "voice": "pt-BR-FranciscaNeural", "pitch": "+30Hz", "rate": "+8%"},
    "infantil": {"label": "🎀 Voz Infantil", "voice": "pt-BR-LeticiaNeural", "fallback": "pt-BR-FranciscaNeural", "pitch": "+38Hz", "rate": "+5%"},
    "docinho": {"label": "✨ Docinho Suave", "voice": "pt-BR-FranciscaNeural", "pitch": "+18Hz", "rate": "+2%"},
    "thalita": {"label": "💚 Thalita Jovem", "voice": "pt-BR-ThalitaMultilingualNeural", "fallback": "pt-BR-FranciscaNeural", "pitch": "+20Hz", "rate": "+6%"},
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
        env_port = os.environ.get("BUDDY_SERIAL_PORT", "").strip()
        if env_port:
            return env_port
        ports = list(serial.tools.list_ports.comports())
        for p in ports:
            desc = (p.description or "").upper()
            hwid = (p.hwid or "").upper()
            if "CH340" in desc or "1A86:7523" in hwid or "USB-SERIAL" in desc or "TTYUSB" in p.device.upper():
                return p.device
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
pi_tts_enabled = True
current_voice_preset = "kawaii"
tts_lock = threading.Lock()


def audio_env():
    """Garante acesso ao PipeWire / PulseAudio / Bluetooth mesmo rodando via systemd."""
    env = os.environ.copy()
    if hasattr(os, "getuid"):
        uid = os.getuid()
        runtime_dir = env.get("XDG_RUNTIME_DIR") or f"/run/user/{uid}"
        if os.path.isdir(runtime_dir):
            env["XDG_RUNTIME_DIR"] = runtime_dir
            env.setdefault("DBUS_SESSION_BUS_ADDRESS", f"unix:path={runtime_dir}/bus")
            pulse_sock = os.path.join(runtime_dir, "pulse", "native")
            if os.path.exists(pulse_sock):
                env.setdefault("PULSE_SERVER", f"unix:{pulse_sock}")
    local_bin = os.path.expanduser("~/.local/bin")
    if local_bin not in env.get("PATH", ""):
        env["PATH"] = f"{local_bin}:{env.get('PATH', '')}"
    return env


def find_edge_tts():
    for candidate in (
        shutil.which("edge-tts"),
        "/usr/local/bin/edge-tts",
        os.path.expanduser("~/.local/bin/edge-tts"),
    ):
        if candidate and os.path.isfile(candidate):
            return candidate
    return None


def generate_tts_mp3(text: str) -> bool:
    """Gera o audio MP3 com voz infantil/feminina pt-BR conforme o preset escolhido."""
    clean = re.sub(r"(<3|:3|\*|_)", "", text).strip()
    if not clean:
        return False
    edge_bin = find_edge_tts()
    if not edge_bin:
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
                    [edge_bin, "--voice", v_name,
                     f"--rate={preset['rate']}", f"--pitch={preset['pitch']}",
                     "--text", clean, "--write-media", AUDIO_FILE],
                    check=True, env=audio_env(),
                    stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=18
                )
                if os.path.isfile(AUDIO_FILE) and os.path.getsize(AUDIO_FILE) > 100:
                    return True
            except Exception:
                continue
        return False


def play_on_pi_async(text: str, has_mp3: bool):
    """Toca o audio no fone Bluetooth / P2 / HDMI do Raspberry Pi via PipeWire/PulseAudio."""
    if not pi_tts_enabled or not text:
        return
    clean = re.sub(r"(<3|:3|\*|_)", "", text).strip()

    def _run():
        env = audio_env()
        with tts_lock:
            if has_mp3 and os.path.isfile(AUDIO_FILE):
                # 1) pw-play (nativo PipeWire no Raspberry Pi OS moderno -> excelente p/ Bluetooth!)
                pw = shutil.which("pw-play")
                if pw:
                    r = subprocess.run([pw, AUDIO_FILE], env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=25)
                    if r.returncode == 0:
                        return
                # 2) mpg123 via PulseAudio/PipeWire
                mpg = shutil.which("mpg123")
                if mpg:
                    for args in ([mpg, "-o", "pulse", "-q", AUDIO_FILE], [mpg, "-q", AUDIO_FILE]):
                        r = subprocess.run(args, env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=25)
                        if r.returncode == 0:
                            return
                # 3) ffplay
                ffp = shutil.which("ffplay")
                if ffp:
                    r = subprocess.run([ffp, "-nodisp", "-autoexit", "-loglevel", "quiet", AUDIO_FILE],
                                       env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=25)
                    if r.returncode == 0:
                        return
            # Fallback offline: espeak-ng voz feminina mais fofa
            espeak = shutil.which("espeak-ng") or shutil.which("espeak")
            if espeak and clean:
                try:
                    subprocess.run([espeak, "-v", "pt-br+f4", "-p", "82", "-s", "155", clean],
                                   env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=20)
                except Exception:
                    pass

    threading.Thread(target=_run, daemon=True).start()


def list_models():
    models = []
    if GEMINI_API_KEY:
        models.append(f"gemini:{GEMINI_MODEL}")
    ollama_ok = False
    try:
        req = urllib.request.Request(f"{OLLAMA_URL}/api/tags")
        with urllib.request.urlopen(req, timeout=2) as resp:
            data = json.loads(resp.read().decode("utf-8"))
            models.extend([m["name"] for m in data.get("models", [])])
            ollama_ok = True
    except Exception:
        pass
    if not models:
        models = [DEFAULT_MODEL]
    return models, ollama_ok


def parse_ai_reply(raw: str):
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
    return mood_key, reply_text


def ask_ai(user_text: str, model: str):
    if model.startswith("gemini:") and GEMINI_API_KEY:
        g_model = model.split(":", 1)[1]
        with history_lock:
            contents = []
            for h in chat_history[-8:]:
                role = "model" if h["role"] == "assistant" else "user"
                contents.append({"role": role, "parts": [{"text": h["content"]}]})
            contents.append({"role": "user", "parts": [{"text": user_text}]})
        payload = {
            "system_instruction": {"parts": [{"text": SYSTEM_PROMPT}]},
            "contents": contents,
            "generationConfig": {"temperature": 0.8, "maxOutputTokens": 150},
        }
        url = f"https://generativelanguage.googleapis.com/v1beta/models/{g_model}:generateContent?key={GEMINI_API_KEY}"
        req = urllib.request.Request(
            url, data=json.dumps(payload).encode("utf-8"),
            headers={"Content-Type": "application/json"}, method="POST"
        )
        with urllib.request.urlopen(req, timeout=30) as resp:
            data = json.loads(resp.read().decode("utf-8"))
        raw = data["candidates"][0]["content"]["parts"][0]["text"]
    else:
        with history_lock:
            msgs = [{"role": "system", "content": SYSTEM_PROMPT}]
            msgs.extend(chat_history[-8:])
            msgs.append({"role": "user", "content": user_text})
        payload = {
            "model": model,
            "messages": msgs,
            "stream": False,
            "options": {"temperature": 0.8, "num_predict": 220},
        }
        req = urllib.request.Request(
            f"{OLLAMA_URL}/api/chat",
            data=json.dumps(payload).encode("utf-8"),
            headers={"Content-Type": "application/json"},
            method="POST",
        )
        with urllib.request.urlopen(req, timeout=120) as resp:
            data = json.loads(resp.read().decode("utf-8"))
        raw = data.get("message", {}).get("content", "")

    mood_key, reply_text = parse_ai_reply(raw)
    with history_lock:
        chat_history.append({"role": "user", "content": user_text})
        chat_history.append({"role": "assistant", "content": f"[{mood_key}] {reply_text}"})
        if len(chat_history) > 16:
            del chat_history[:-16]
    return mood_key, reply_text


def get_local_ip():
    try:
        s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        s.connect(("8.8.8.8", 80))
        ip = s.getsockname()[0]
        s.close()
        return ip
    except Exception:
        return "127.0.0.1"


HTML_PAGE = """<!DOCTYPE html>
<html lang="pt-BR">
<head>
<meta charset="UTF-8" />
<meta name="viewport" content="width=device-width, initial-scale=1.0" />
<title>Buddy da Maria Clara - Raspberry Pi</title>
<style>
  :root { --bg:#140f1d; --card:#1f172d; --pink:#ff6eb9; --mint:#55f5aa; --gold:#ffd746; --text:#fff7fc; --muted:#b9a7cf; }
  * { box-sizing:border-box; font-family:'Segoe UI',system-ui,sans-serif; }
  body { margin:0; background:radial-gradient(circle at top,#28173b,var(--bg)); color:var(--text); min-height:100vh; display:flex; justify-content:center; padding:12px; }
  .app { width:100%; max-width:720px; background:var(--card); border:2px solid #3c2957; border-radius:22px; padding:16px; display:flex; flex-direction:column; gap:12px; }
  .top { display:flex; justify-content:space-between; align-items:center; flex-wrap:wrap; gap:8px; }
  .title { font-size:1.3rem; font-weight:800; color:var(--pink); }
  .title span { color:var(--mint); }
  .badges { display:flex; gap:6px; flex-wrap:wrap; font-size:0.78rem; }
  .badge { padding:4px 9px; border-radius:999px; background:#2c2140; border:1px solid #4a3769; }
  .badge.ok { border-color:var(--mint); color:var(--mint); }
  .badge.warn { border-color:var(--gold); color:var(--gold); }
  .tabs { display:flex; gap:8px; }
  .tab { flex:1; padding:10px; border-radius:14px; border:2px solid #3c2957; background:#261c38; color:var(--muted); font-weight:700; cursor:pointer; }
  .tab.active { border-color:var(--pink); color:var(--text); background:#381d45; }
  .chat-box { height:270px; overflow-y:auto; background:#120d1a; border-radius:16px; padding:12px; border:1px solid #33224a; display:flex; flex-direction:column; gap:10px; }
  .msg { max-width:86%; padding:10px 13px; border-radius:15px; line-height:1.4; font-size:0.95rem; }
  .msg.user { align-self:flex-end; background:#3c1f4d; border:1px solid var(--pink); }
  .msg.buddy { align-self:flex-start; background:#17332a; border:1px solid var(--mint); }
  .msg .meta { font-size:0.72rem; color:var(--muted); margin-bottom:3px; font-weight:700; }
  .row { display:flex; gap:8px; align-items:center; flex-wrap:wrap; }
  input[type=text], select { flex:1; min-width:130px; padding:11px 13px; border-radius:14px; border:2px solid #3c2957; background:#140f1d; color:var(--text); font-size:0.96rem; outline:none; }
  button.primary { padding:11px 16px; border-radius:14px; border:none; font-weight:800; background:linear-gradient(135deg,var(--pink),#ff4d9e); color:#1a0c18; cursor:pointer; }
  button.primary:disabled { opacity:0.5; }
  button.chip { padding:7px 10px; border-radius:12px; border:1px solid #493469; background:#271d38; color:var(--text); cursor:pointer; font-size:0.80rem; font-weight:600; }
  button.chip.on { border-color:var(--mint); color:var(--mint); }
  .controls { background:#171124; border:1px solid #33224a; border-radius:16px; padding:11px; display:flex; flex-direction:column; gap:8px; }
  .controls label { font-size:0.78rem; color:var(--muted); font-weight:700; }
  .hint { font-size:0.75rem; color:var(--muted); }
  .hidden { display:none !important; }
</style>
</head>
<body>
<div class="app">
  <div class="top">
    <div class="title">🍓 Buddy da <span>Maria Clara</span></div>
    <div class="badges">
      <div id="bSerial" class="badge">ESP32: ...</div>
      <div id="bAi" class="badge">IA: ...</div>
    </div>
  </div>
  <div class="tabs">
    <button id="tAi" class="tab active" onclick="setTab('ai')">✨ Conversar com IA</button>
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
    <div class="row" style="margin-bottom:8px">
      <button id="btnPiTts" class="chip on" onclick="togglePiTts()" title="Toca no fone/caixa ligada no Raspberry Pi">🍓 Voz Pi: ON</button>
      <button id="btnWebTts" class="chip on" onclick="toggleWebTts()" title="Toca no celular/navegador">📱 Voz Aqui: ON</button>
      <button class="chip" onclick="testVoice()">🔊 Testar Voz</button>
      <button class="chip" onclick="clearChat()">🧹 Limpar</button>
    </div>
    <div id="chatBox" class="chat-box">
      <div class="msg buddy"><div class="meta">🌸 Buddy</div>Oi Maria Clara! Pode escrever (ou usar o microfone do teclado no celular) para conversar comigo! :3</div>
    </div>
    <div class="row" style="margin-top:8px">
      <button id="btnMic" class="chip" onclick="startMic()" title="Falar no microfone (funciona em localhost)">🎤</button>
      <input id="aiInput" type="text" placeholder="Escreva para o Buddy..." onkeydown="if(event.key==='Enter') sendAi()" />
      <button id="btnAi" class="primary" onclick="sendAi()">Enviar ✨</button>
    </div>
    <div class="hint" style="margin-top:6px">💡 No celular, use o microfone do próprio teclado para falar! No Raspberry Pi, abra <b>http://localhost:8765</b> para usar o botão 🎤.</div>
  </div>
  <div id="panelDad" class="hidden">
    <div class="controls">
      <label>Carinha do Buddy:</label>
      <select id="dadMood">
        <option value="HAPPY">💖 Feliz / Carinho</option>
        <option value="STARRY">⭐ Olhos de Estrela</option>
        <option value="KISS">😘 Beijinho</option>
        <option value="GIGGLE">😂 Risadinha</option>
        <option value="JUMP">🎉 Pulinho Uhuuu!</option>
        <option value="WINK">😉 Piscadinha</option>
        <option value="SHY">😳 Envergonhado</option>
        <option value="SLEEP">🌙 Boa noite</option>
      </select>
      <div class="row">
        <input id="dadInput" type="text" placeholder="Recadinho para a telinha dela..." onkeydown="if(event.key==='Enter') sendDirect()" />
        <button class="primary" onclick="sendDirect()">Mostrar 💌</button>
      </div>
    </div>
  </div>
  <div class="controls">
    <label>🎨 Atalhos rápidos:</label>
    <div class="row">
      <button class="chip" onclick="sendCmd('THEME:0')">🌸 Rosa</button>
      <button class="chip" onclick="sendCmd('THEME:1')">💚 Verde</button>
      <button class="chip" onclick="sendCmd('THEME:2')">🩵 Ciano</button>
      <button class="chip" onclick="sendCmd('THEME:3')">💜 Lilás</button>
      <button class="chip" onclick="sendCmd('THEME:4')">⭐ Sol</button>
      <button class="chip" onclick="sendCmd('ACC:1')">🐱 Gatinho</button>
      <button class="chip" onclick="sendCmd('ACC:2')">🎀 Lacinho</button>
      <button class="chip" onclick="sendCmd('ACC:3')">👑 Coroa</button>
      <button class="chip" onclick="sendCmd('ACC:4')">🐰 Coelho</button>
      <button class="chip" onclick="sendCmd('ACC:5')">⭐ Óculos</button>
      <button class="chip" onclick="sendCmd('ACC:6')">🌸 Sakura</button>
    </div>
  </div>
</div>
<audio id="buddyAudio" preload="none"></audio>
<script>
let piTtsOn = true;
let webTtsOn = true;

function setTab(t){
  tAi.classList.toggle('active', t==='ai'); tDad.classList.toggle('active', t==='dad');
  panelAi.classList.toggle('hidden', t!=='ai'); panelDad.classList.toggle('hidden', t!=='dad');
}
function addMsg(who, meta, text){
  const d=document.createElement('div'); d.className='msg '+who;
  d.innerHTML='<div class="meta">'+meta+'</div>'+text.replace(/</g,'&lt;');
  chatBox.appendChild(d); chatBox.scrollTop=chatBox.scrollHeight;
}
function playBrowserVoice(text, hasMp3){
  if (!webTtsOn) return;
  if (hasMp3) {
    const a = document.getElementById('buddyAudio');
    a.src = '/api/audio.mp3?t=' + Date.now();
    a.play().catch(() => fallbackSpeech(text));
  } else {
    fallbackSpeech(text);
  }
}
function fallbackSpeech(text){
  if (!('speechSynthesis' in window)) return;
  try {
    window.speechSynthesis.cancel();
    const u = new SpeechSynthesisUtterance(text.replace(/<3|:3/g, ''));
    u.lang = 'pt-BR'; u.pitch = 1.2; u.rate = 1.05;
    window.speechSynthesis.speak(u);
  } catch(e){}
}
async function refreshStatus(){
  try{
    const j = await (await fetch('/api/status')).json();
    bSerial.textContent = j.serial_ok ? ('ESP32: '+j.port+' OK') : 'ESP32: off';
    bSerial.className = 'badge '+(j.serial_ok?'ok':'warn');
    bAi.textContent = (j.ollama_ok || j.gemini_ok) ? 'IA: pronta' : 'IA: offline';
    bAi.className = 'badge '+((j.ollama_ok||j.gemini_ok)?'ok':'warn');
    if (modelSel.options.length === 0 && j.models) {
      j.models.forEach(m=>{ const o=document.createElement('option'); o.value=m; o.textContent='IA: '+m; modelSel.appendChild(o); });
    }
  }catch(e){}
}
async function togglePiTts(){
  piTtsOn = !piTtsOn;
  btnPiTts.textContent = piTtsOn ? '🍓 Voz Pi: ON' : '🍓 Voz Pi: OFF';
  btnPiTts.classList.toggle('on', piTtsOn);
  await fetch('/api/tts', {method:'POST', headers:{'Content-Type':'application/json'}, body:JSON.stringify({enabled:piTtsOn})});
}
function toggleWebTts(){
  webTtsOn = !webTtsOn;
  btnWebTts.textContent = webTtsOn ? '📱 Voz Aqui: ON' : '📱 Voz Aqui: OFF';
  btnWebTts.classList.toggle('on', webTtsOn);
}
async function setVoice(){
  await fetch('/api/voice', {method:'POST', headers:{'Content-Type':'application/json'}, body:JSON.stringify({preset:voiceSel.value})});
  testVoice();
}
async function testVoice(){
  const j = await (await fetch('/api/say', {method:'POST', headers:{'Content-Type':'application/json'}, body:JSON.stringify({text:'Oi Maria Clara! Eu sou a sua amiguinha Buddy! Vamos brincar?', mood:'STARRY'})})).json();
  playBrowserVoice('Oi Maria Clara! Eu sou a sua amiguinha Buddy! Vamos brincar?', j.has_mp3);
}
function startMic(){
  const SR = window.SpeechRecognition || window.webkitSpeechRecognition;
  if (!SR || (!location.protocol.startsWith('https') && location.hostname !== 'localhost' && location.hostname !== '127.0.0.1')) {
    alert('O microfone direto da página só funciona em http://localhost:8765 (no Raspberry Pi). No celular, toque na caixa de texto e use o microfone do próprio teclado!');
    return;
  }
  const rec = new SR(); rec.lang = 'pt-BR';
  btnMic.textContent = '🔴';
  rec.onresult = (e)=>{ aiInput.value = e.results[0][0].transcript; btnMic.textContent='🎤'; sendAi(); };
  rec.onerror = ()=>{ btnMic.textContent='🎤'; };
  rec.onend = ()=>{ btnMic.textContent='🎤'; };
  rec.start();
}
async function sendAi(){
  const text = aiInput.value.trim(); if (!text) return;
  aiInput.value=''; btnAi.disabled=true;
  addMsg('user', '💖 Maria Clara', text);
  try{
    const j = await (await fetch('/api/chat', {method:'POST', headers:{'Content-Type':'application/json'}, body:JSON.stringify({text, model:modelSel.value})})).json();
    if (j.error) addMsg('buddy', '⚠️ Aviso', j.error);
    else {
      addMsg('buddy', '🌸 Buddy ['+j.mood+']', j.reply);
      playBrowserVoice(j.reply, j.has_mp3);
    }
  }catch(e){ addMsg('buddy', '⚠️ Erro', 'Falha de conexao.'); }
  btnAi.disabled=false; aiInput.focus();
}
async function sendDirect(){
  const text = dadInput.value.trim(); if (!text) return;
  const j = await (await fetch('/api/say', {method:'POST', headers:{'Content-Type':'application/json'}, body:JSON.stringify({text, mood:dadMood.value})})).json();
  playBrowserVoice(text, j.has_mp3);
  dadInput.value='';
}
async function sendCmd(cmd){
  await fetch('/api/cmd', {method:'POST', headers:{'Content-Type':'application/json'}, body:JSON.stringify({cmd})});
}
async function clearChat(){
  await fetch('/api/clear', {method:'POST'});
  chatBox.innerHTML='<div class="msg buddy"><div class="meta">🌸 Buddy</div>Conversa limpinha! :3</div>';
}
refreshStatus(); setInterval(refreshStatus, 5000);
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
            models, ollama_ok = list_models()
            ping = buddy.send_cmd("PING")
            self._send_json({
                "serial_ok": ping.startswith("PONG") or ping == "SENT",
                "port": buddy.port_name or "/dev/ttyUSB0",
                "ollama_ok": ollama_ok,
                "gemini_ok": bool(GEMINI_API_KEY),
                "models": models,
                "pi_tts_enabled": pi_tts_enabled,
            })
        else:
            self.send_error(404)

    def do_POST(self):
        global pi_tts_enabled, current_voice_preset
        length = int(self.headers.get("Content-Length", "0"))
        data = json.loads(self.rfile.read(length).decode("utf-8")) if length > 0 else {}

        if self.path == "/api/chat":
            text = (data.get("text") or "").strip()
            model = data.get("model") or DEFAULT_MODEL
            if not text:
                return self._send_json({"error": "Mensagem vazia"}, 400)
            buddy.send_cmd("THINK")
            try:
                mood_key, reply = ask_ai(text, model)
                ack = buddy.send_cmd(f"SAY:{mood_key}|{reply}")
                has_mp3 = generate_tts_mp3(reply)
                play_on_pi_async(reply, has_mp3)
                self._send_json({"mood": mood_key, "reply": reply, "ack": ack, "has_mp3": has_mp3})
            except Exception as exc:
                buddy.send_cmd("SAY:SURPRISED|Ops! Nao consegui falar com a IA agora.")
                self._send_json({"error": str(exc)}, 500)

        elif self.path == "/api/say":
            text = (data.get("text") or "").strip()
            mood_key = (data.get("mood") or "HAPPY").upper()
            ack = buddy.send_cmd(f"SAY:{mood_key}|{text}")
            has_mp3 = generate_tts_mp3(text)
            play_on_pi_async(text, has_mp3)
            self._send_json({"ok": True, "ack": ack, "has_mp3": has_mp3})

        elif self.path == "/api/cmd":
            ack = buddy.send_cmd((data.get("cmd") or "").strip())
            self._send_json({"ok": True, "ack": ack})

        elif self.path == "/api/tts":
            pi_tts_enabled = bool(data.get("enabled", True))
            self._send_json({"ok": True, "pi_tts_enabled": pi_tts_enabled})

        elif self.path == "/api/voice":
            p = (data.get("preset") or "kawaii").strip()
            if p in VOICE_PRESETS:
                current_voice_preset = p
            self._send_json({"ok": True, "preset": current_voice_preset})

        elif self.path == "/api/clear":
            with history_lock:
                chat_history.clear()
            self._send_json({"ok": True})
        else:
            self.send_error(404)


if __name__ == "__main__":
    ip = get_local_ip()
    print("=== Buddy da Maria Clara (Raspberry Pi 4) ===")
    print(f"Acesse no celular ou PC: http://{ip}:{PORT}")
    ThreadingHTTPServer((HOST, PORT), Handler).serve_forever()
