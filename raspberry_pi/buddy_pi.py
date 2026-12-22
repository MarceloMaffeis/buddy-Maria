#!/usr/bin/env python3
"""
Buddy da Maria Clara v5.0 Arcade Edition — Servidor para Raspberry Pi 4 (4GB) + Celular
- Acessivel pelo celular/tablet/PC na rede Wi-Fi (porta 8765)
- Conecta automaticamente no ESP32-S3 via USB (/dev/ttyUSB0 ou COM*)
- Chat IA Local (Ollama) OU Gemini API (GEMINI_API_KEY) + voz pt-BR (Pi Bluetooth/P2 e navegador)
- Nova aba Jogos & Controle: Snake, Pac-Neon, Genius, Estrelas, Velha, Oraculo, Abajur, Ranking
  com teclado no PC/Pi, D-Pad + pads Genius touch no celular e sintetizador 8-bit chiptune!
"""

import json
import os
import queue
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
    "Voce mora em uma telinha de ESP32-S3, adora rosa, verde, gatinhos, estrelinhas, jogos arcade e desenhos manga. "
    "Responda sempre em portugues do Brasil, com linguagem simples, positiva e 100% segura para criancas. "
    "Responda em no maximo 2 frases curtinhas (ate 180 caracteres) para caber no balaozinho da sua tela. "
    "Nao use emojis Unicode (use no maximo :3 ou <3). "
    "Comece SEMPRE com EXATAMENTE UMA destas tags de emocao: "
    "[FELIZ], [ESTRELAS], [RISADA], [BEIJO], [VERGONHA], [SURPRESO], [PULO], [PISCADA] ou [SONO]."
)

VOICE_PRESETS = {
    "kawaii":   {"label": "🌸 Menininha Kawaii", "voice": "pt-BR-FranciscaNeural", "pitch": "+30Hz", "rate": "+8%"},
    "infantil": {"label": "🎀 Voz Infantil", "voice": "pt-BR-LeticiaNeural", "fallback": "pt-BR-FranciscaNeural", "pitch": "+38Hz", "rate": "+5%"},
    "docinho":  {"label": "✨ Docinho Suave", "voice": "pt-BR-FranciscaNeural", "pitch": "+18Hz", "rate": "+2%"},
    "thalita":  {"label": "💚 Thalita Jovem", "voice": "pt-BR-ThalitaMultilingualNeural", "fallback": "pt-BR-FranciscaNeural", "pitch": "+20Hz", "rate": "+6%"},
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


class EventHub:
    def __init__(self):
        self.lock = threading.Lock()
        self.clients = set()

    def subscribe(self) -> queue.Queue:
        q = queue.Queue(maxsize=128)
        with self.lock:
            self.clients.add(q)
        return q

    def unsubscribe(self, q: queue.Queue):
        with self.lock:
            self.clients.discard(q)

    def publish(self, event_obj: dict):
        payload = json.dumps(event_obj, ensure_ascii=False)
        with self.lock:
            dead = []
            for q in self.clients:
                try:
                    q.put_nowait(payload)
                except queue.Full:
                    dead.append(q)
            for q in dead:
                self.clients.discard(q)


events = EventHub()


class BuddySerial:
    def __init__(self):
        self.tx_lock = threading.Lock()
        self.ack_lock = threading.Lock()
        self.ack_event = threading.Event()
        self.last_ack = ""
        self.ser = None
        self.port_name = None
        self.connected = False
        self.last_state = {"mode": "BUDDY", "score": 0, "meta": 0}
        self.running = True
        self.last_ping_ts = 0.0
        self.thread = threading.Thread(target=self._reader_loop, daemon=True)
        self.thread.start()

    def find_port(self):
        env_port = os.environ.get("BUDDY_SERIAL_PORT", "").strip()
        if env_port:
            return env_port
        ports = list(serial.tools.list_ports.comports())
        for p in ports:
            desc = (p.description or "").upper()
            hwid = (p.hwid or "").upper()
            if any(tag in desc or tag in hwid for tag in ("CH340", "1A86:7523", "USB-SERIAL", "CP210")) or "TTYUSB" in p.device.upper():
                return p.device
        return ports[0].device if ports else None

    def _open_port(self, port: str):
        s = serial.Serial()
        s.port = port
        s.baudrate = 115200
        s.timeout = 0.05
        s.write_timeout = 0.2
        s.dtr = False
        s.rts = False
        s.open()
        return s

    def _close_locked(self):
        if self.ser:
            try:
                self.ser.close()
            except Exception:
                pass
        self.ser = None
        if self.connected:
            self.connected = False
            events.publish({"type": "CONN", "ok": False, "port": self.port_name or ""})

    def send_fast(self, line: str) -> bool:
        with self.tx_lock:
            if not self.ser or not self.ser.is_open:
                return False
            try:
                clean = line.replace("\r", " ").replace("\n", " ").strip()
                self.ser.write((clean + "\n").encode("utf-8", errors="ignore"))
                self.ser.flush()
                return True
            except Exception:
                self._close_locked()
                return False

    def send_cmd(self, line: str, wait_ack: bool = True) -> str:
        with self.ack_lock:
            self.last_ack = ""
            self.ack_event.clear()
            if not self.send_fast(line):
                return "ERR:NO_PORT"
            if not wait_ack:
                return "SENT"
            if self.ack_event.wait(0.65):
                return self.last_ack or "SENT"
            return "SENT"

    def _handle_line(self, txt: str):
        if txt.startswith("SFX:"):
            events.publish({"type": "SFX", "name": txt[4:].strip()})
        elif txt.startswith("STATE:"):
            parts = txt[6:].split("|")
            if len(parts) >= 3:
                mode = parts[0].strip()
                try:
                    score = int(parts[1])
                    meta = int(parts[2])
                except ValueError:
                    score, meta = 0, 0
                self.last_state = {"mode": mode, "score": score, "meta": meta}
                events.publish({"type": "STATE", "mode": mode, "score": score, "meta": meta})
        elif txt.startswith("READY|"):
            self.last_state = {"mode": "BUDDY", "score": 0, "meta": 0}
            events.publish({"type": "STATE", "mode": "BUDDY", "score": 0, "meta": 0})
        elif txt.startswith(("ACK:", "PONG")):
            self.last_ack = txt
            self.ack_event.set()

    def _reader_loop(self):
        buf = bytearray()
        while self.running:
            if not self.ser or not self.ser.is_open:
                port = self.find_port()
                if port:
                    try:
                        s = self._open_port(port)
                        with self.tx_lock:
                            self.ser = s
                            self.port_name = port
                            self.connected = True
                        events.publish({"type": "CONN", "ok": True, "port": port})
                        self.send_fast("PING")
                        self.send_fast("SYNC")
                        self.last_ping_ts = time.monotonic()
                    except Exception:
                        time.sleep(1.2)
                else:
                    time.sleep(1.0)
                continue

            now = time.monotonic()
            if now - self.last_ping_ts >= 2.2:
                self.send_fast("PING")
                self.last_ping_ts = now

            try:
                chunk = self.ser.read(256)
                if chunk:
                    buf.extend(chunk)
                    while b"\n" in buf:
                        raw, _, rest = buf.partition(b"\n")
                        buf = bytearray(rest)
                        txt = raw.decode("utf-8", errors="replace").strip()
                        if txt:
                            self._handle_line(txt)
            except Exception:
                with self.tx_lock:
                    self._close_locked()
                time.sleep(0.8)


buddy = BuddySerial()
chat_history = []
history_lock = threading.Lock()
pi_tts_enabled = True
current_voice_preset = "kawaii"
tts_lock = threading.Lock()


def audio_env():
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
    if not pi_tts_enabled or not text:
        return
    clean = re.sub(r"(<3|:3|\*|_)", "", text).strip()

    def _run():
        env = audio_env()
        with tts_lock:
            if has_mp3 and os.path.isfile(AUDIO_FILE):
                pw = shutil.which("pw-play")
                if pw:
                    r = subprocess.run([pw, AUDIO_FILE], env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=25)
                    if r.returncode == 0:
                        return
                mpg = shutil.which("mpg123")
                if mpg:
                    for args in ([mpg, "-o", "pulse", "-q", AUDIO_FILE], [mpg, "-q", AUDIO_FILE]):
                        r = subprocess.run(args, env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=25)
                        if r.returncode == 0:
                            return
                ffp = shutil.which("ffplay")
                if ffp:
                    r = subprocess.run([ffp, "-nodisp", "-autoexit", "-loglevel", "quiet", AUDIO_FILE],
                                       env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=25)
                    if r.returncode == 0:
                        return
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
<meta name="viewport" content="width=device-width, initial-scale=1.0, maximum-scale=1.0, user-scalable=no" />
<title>Buddy da Maria Clara v5.4 — Raspberry Pi &amp; Celular</title>
<style>
  :root { --bg:#120d1c; --card:#1d152c; --pink:#ff6eb9; --cyan:#2df0ff; --mint:#55f5aa; --gold:#ffd746; --lilac:#c87dff; --text:#fff7fc; --muted:#b9a7cf; }
  * { box-sizing:border-box; font-family:'Segoe UI',system-ui,sans-serif; }
  body { margin:0; background:radial-gradient(circle at top,#28173b,var(--bg)); color:var(--text); min-height:100vh; display:flex; justify-content:center; padding:10px; }
  .app { width:100%; max-width:780px; background:var(--card); border:2px solid #3c2957; border-radius:22px; padding:14px; display:flex; flex-direction:column; gap:12px; }
  .top { display:flex; justify-content:space-between; align-items:center; flex-wrap:wrap; gap:8px; }
  .title { font-size:1.25rem; font-weight:800; color:var(--pink); }
  .title span { color:var(--mint); }
  .badges { display:flex; gap:6px; flex-wrap:wrap; font-size:0.78rem; }
  .badge { padding:4px 9px; border-radius:999px; background:#2c2140; border:1px solid #4a3769; }
  .badge.ok { border-color:var(--mint); color:var(--mint); }
  .badge.warn { border-color:var(--gold); color:var(--gold); }
  .tabs { display:grid; grid-template-columns:repeat(5, 1fr); gap:6px; }
  .tab {
    padding:9px 4px; border-radius:14px; border:2px solid #3c2957; background:#261c38; color:var(--muted);
    font-weight:700; cursor:pointer; font-size:0.8rem; display:flex; flex-direction:column;
    align-items:center; justify-content:center; gap:2px;
  }
  .tab.active { border-color:var(--pink); color:var(--text); background:#381d45; }
  .tab.dad.active { border-color:var(--gold); color:var(--gold); background:#332914; }
  .tab.arcade.active { border-color:var(--cyan); background:#142a42; color:var(--cyan); }
  .tab.care.active { border-color:var(--mint); background:#14332a; color:var(--mint); }
  .tab.style.active { border-color:var(--lilac); background:#2d1b46; color:var(--lilac); }
  .section-head { display:flex; justify-content:space-between; align-items:center; flex-wrap:wrap; gap:6px; padding-bottom:4px; border-bottom:1px solid #33224a; margin-bottom:2px; }
  .section-title { font-size:0.98rem; font-weight:800; color:var(--text); }
  .section-sub { font-size:0.76rem; color:var(--muted); }
  .action-grid { display:grid; grid-template-columns:repeat(2, 1fr); gap:8px; }
  @media (max-width:420px) { .action-grid { grid-template-columns:1fr; } }
  .action-card {
    padding:12px 11px; border-radius:15px; border:2px solid #3b2d59; background:#1c1733; color:var(--text);
    cursor:pointer; text-align:left; display:flex; flex-direction:column; gap:3px;
  }
  .action-card:active { transform:scale(0.97); }
  .action-card .ac-ico { font-size:1.45rem; line-height:1; }
  .action-card .ac-title { font-weight:800; font-size:0.9rem; }
  .action-card .ac-desc { font-size:0.73rem; color:var(--muted); line-height:1.3; }
  .choice-grid { display:grid; grid-template-columns:repeat(auto-fill, minmax(105px, 1fr)); gap:7px; }
  .choice-btn { padding:10px 8px; border-radius:13px; border:2px solid #3b2d59; background:#1c1733; color:var(--text); font-weight:700; cursor:pointer; font-size:0.83rem; text-align:center; }
  .choice-btn:active { transform:scale(0.96); }
  .status-pill { font-size:0.78rem; color:var(--mint); background:#122922; border:1px solid #2b6b54; padding:6px 10px; border-radius:11px; }
  .chat-box { height:300px; overflow-y:auto; background:#120d1a; border-radius:16px; padding:12px; border:1px solid #33224a; display:flex; flex-direction:column; gap:10px; }
  .msg { max-width:86%; padding:10px 13px; border-radius:15px; line-height:1.4; font-size:0.94rem; }
  .msg.user { align-self:flex-end; background:#3c1f4d; border:1px solid var(--pink); }
  .msg.buddy { align-self:flex-start; background:#17332a; border:1px solid var(--mint); }
  .msg .meta { font-size:0.72rem; color:var(--muted); margin-bottom:3px; font-weight:700; }
  .row { display:flex; gap:7px; align-items:center; flex-wrap:wrap; }
  input[type=text], select { flex:1; min-width:120px; padding:10px 12px; border-radius:14px; border:2px solid #3c2957; background:#140f1d; color:var(--text); font-size:0.94rem; outline:none; }
  button.primary { padding:10px 15px; border-radius:14px; border:none; font-weight:800; background:linear-gradient(135deg,var(--pink),#ff4d9e); color:#1a0c18; cursor:pointer; }
  button.primary:disabled { opacity:0.5; }
  button.chip { padding:7px 10px; border-radius:12px; border:1px solid #493469; background:#271d38; color:var(--text); cursor:pointer; font-size:0.80rem; font-weight:600; }
  button.chip.on { border-color:var(--mint); color:var(--mint); }
  .controls { background:#171124; border:1px solid #33224a; border-radius:16px; padding:11px; display:flex; flex-direction:column; gap:8px; }
  .controls label { font-size:0.78rem; color:var(--muted); font-weight:700; }
  .hint { font-size:0.75rem; color:var(--muted); }
  .hidden { display:none !important; }
  .arcade-hud { display:flex; justify-content:space-between; align-items:center; flex-wrap:wrap; gap:6px; background:#101428; border:2px solid var(--cyan); border-radius:16px; padding:10px 12px; }
  .arcade-mode { font-family:Consolas,monospace; font-size:0.98rem; font-weight:800; color:var(--mint); }
  .arcade-score { font-family:Consolas,monospace; font-size:1.1rem; font-weight:800; color:var(--gold); }
  .arcade-sfx { font-family:Consolas,monospace; font-size:0.76rem; color:var(--muted); width:100%; }
  .game-grid { display:grid; grid-template-columns:repeat(3, 1fr); gap:7px; }
  .game-btn { padding:9px 6px; border-radius:13px; border:2px solid #3b2d59; background:#1c1733; color:var(--text); font-weight:700; cursor:pointer; font-size:0.82rem; text-align:center; }
  .game-btn:active { transform:scale(0.95); }
  .pad-wrap { display:grid; grid-template-columns:1fr 1fr; gap:10px; align-items:center; }
  @media (max-width:540px) { .pad-wrap { grid-template-columns:1fr; } }
  .dpad { display:grid; grid-template-columns:62px 62px 62px; grid-template-rows:54px 54px 54px; gap:6px; justify-content:center; user-select:none; touch-action:manipulation; }
  .dpad button { border-radius:14px; border:2px solid #3a4f7a; background:#141c38; color:var(--cyan); font-size:1.3rem; font-weight:800; cursor:pointer; }
  .dpad button:active { background:var(--cyan); color:#091020; }
  .dpad .ok-btn { border-color:var(--mint); color:var(--mint); font-size:0.92rem; }
  .genius-grid { display:grid; grid-template-columns:1fr 1fr; gap:8px; user-select:none; touch-action:manipulation; }
  .gpad { padding:16px 8px; border-radius:14px; font-weight:800; font-size:0.92rem; cursor:pointer; border:2px solid transparent; color:#fff; }
  .gpad:active, .gpad.lit { filter:brightness(1.65); transform:scale(0.96); border-color:#fff !important; }
  .g0 { background:#6b1544; border-color:#ff4fa3; }
  .g1 { background:#115730; border-color:#32ff82; }
  .g2 { background:#0f4660; border-color:#2df0ff; }
  .g3 { background:#664c0d; border-color:#ffd746; }
</style>
</head>
<body>
<div class="app">
  <div class="top">
    <div class="title">🍓 Buddy da <span>Maria Clara</span> <small style="font-size:0.7rem;color:var(--cyan)">v5.4</small></div>
    <div class="badges">
      <div id="bSerial" class="badge">ESP32: ...</div>
      <div id="bAi" class="badge">IA: ...</div>
    </div>
  </div>
  <div class="tabs">
    <button id="tAi" class="tab active" onclick="setTab('ai')"><span>✨</span><span>Chat</span></button>
    <button id="tArcade" class="tab arcade" onclick="setTab('arcade')"><span>🎮</span><span>Jogos</span></button>
    <button id="tCare" class="tab care" onclick="setTab('care')"><span>💖</span><span>Cuidar</span></button>
    <button id="tStyle" class="tab style" onclick="setTab('style')"><span>🎀</span><span>Formas</span></button>
    <button id="tDad" class="tab dad" onclick="setTab('dad')"><span>💌</span><span>Recado</span></button>
  </div>

  <!-- TAB 1: AI CHAT -->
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
      <button id="btnPiTts" class="chip on" onclick="togglePiTts()">🍓 Voz Pi: ON</button>
      <button id="btnWebTts" class="chip on" onclick="toggleWebTts()">📱 Voz Aqui: ON</button>
      <button class="chip" onclick="testVoice()">🔊 Testar Voz</button>
      <button class="chip" onclick="clearChat()">🧹 Limpar</button>
    </div>
    <div id="chatBox" class="chat-box">
      <div class="msg buddy"><div class="meta">🌸 Buddy</div>Oi Maria Clara! Converse comigo ou abra a aba <b>🎮 Jogos</b> para jogar Snake, Pac-Neon e Genius pelo celular ou teclado! :3</div>
    </div>
    <div class="row" style="margin-top:8px">
      <button id="btnMic" class="chip" onclick="startMic()">🎤</button>
      <input id="aiInput" type="text" placeholder="Escreva para a Buddy..." onkeydown="if(event.key==='Enter') sendAi()" />
      <button id="btnAi" class="primary" onclick="sendAi()">Enviar ✨</button>
    </div>
    <div class="hint" style="margin-top:6px">💡 No celular, use o microfone do teclado para falar ou abra a aba <b>🎮 Jogos</b> para jogar com D-Pad e som 8-bit!</div>
  </div>

  <!-- TAB 2: DIRECT MESSAGE -->
  <div id="panelDad" class="hidden">
    <div class="controls">
      <label>Carinha da Buddy:</label>
      <select id="dadMood">
        <option value="HAPPY">💖 Feliz / Carinho</option>
        <option value="STARRY">⭐ Olhos de Estrela</option>
        <option value="KISS">😘 Beijinho</option>
        <option value="GIGGLE">😂 Risadinha</option>
        <option value="JUMP">🎉 Pulinho Uhuuu!</option>
        <option value="WINK">😉 Piscadinha</option>
        <option value="SHY">😳 Envergonhada</option>
        <option value="SLEEP">🌙 Boa noite</option>
      </select>
      <div class="row">
        <input id="dadInput" type="text" placeholder="Recadinho para a telinha dela..." onkeydown="if(event.key==='Enter') sendDirect()" />
        <button class="primary" onclick="sendDirect()">Mostrar 💌</button>
      </div>
    </div>
  </div>

  <!-- TAB 3: ARCADE GAMES + KEYBOARD/MOBILE + 8-BIT AUDIO -->
  <div id="panelArcade" class="hidden">
    <div class="arcade-hud">
      <div id="arcMode" class="arcade-mode">TELA: BUDDY</div>
      <div id="arcScore" class="arcade-score">PTS: 0</div>
      <div id="arcSfx" class="arcade-sfx">♪ Toque em qualquer botão ou use o teclado para ativar o som 8-bit!</div>
    </div>

    <div class="controls" style="margin-top:8px">
      <label>🕹️ Escolher jogo no ESP32-S3:</label>
      <div class="game-grid">
        <button class="game-btn" style="border-color:#32ff82" onclick="launchGame('SNAKE')">🐍 Snake</button>
        <button class="game-btn" style="border-color:#ffe028" onclick="launchGame('PAC')">👻 Pac-Neon</button>
        <button class="game-btn" style="border-color:#eb32ff" onclick="launchGame('GENIUS')">🎵 Genius</button>
        <button class="game-btn" style="border-color:#55f5aa" onclick="launchGame('RPG')">⚔️ RPG Aventura</button>
        <button class="game-btn" style="border-color:#f8f2e0" onclick="launchGame('CHESS')">♟️ Xadrez</button>
        <button class="game-btn" style="border-color:#ff3750" onclick="launchGame('CHECKERS')">🔴 Dama</button>
        <button class="game-btn" style="border-color:#ffd746" onclick="launchGame('STARS')">⭐ Estrelas</button>
        <button class="game-btn" style="border-color:#ff6eb9" onclick="launchGame('VELHA')">⭕ Velha</button>
        <button class="game-btn" style="border-color:#c87dff" onclick="launchGame('ORACLE')">🔮 Oráculo</button>
        <button class="game-btn" style="border-color:#2df0ff" onclick="launchGame('ABAJUR')">🌙 Abajur</button>
        <button class="game-btn" style="border-color:#ffc323" onclick="launchGame('RANKING')">🏆 Ranking</button>
        <button class="game-btn" style="border-color:#2df0ff" onclick="launchGame('MENU')">📜 Lista ESP</button>
        <button class="game-btn" style="border-color:#ff6eb9" onclick="launchGame('BUDDY')">🌸 Rosto</button>
      </div>
    </div>

    <div class="controls" style="margin-top:8px">
      <div class="row" style="justify-content:space-between">
        <div class="row">
          <button id="btnSfx" class="chip on" onclick="toggleSfx()">🔊 Som 8-Bit: ON</button>
          <button id="btnBgm" class="chip on" onclick="toggleBgm()">🎵 Música: ON</button>
          <button class="chip" onclick="test8Bit()">♪ Testar</button>
        </div>
        <div class="row">
          <label style="margin:0">Vol:</label>
          <input id="volSlider" type="range" min="0" max="100" value="70" oninput="setVol(this.value)" style="width:82px" />
        </div>
      </div>

      <div class="pad-wrap" style="margin-top:6px">
        <div>
          <label style="display:block;text-align:center;margin-bottom:6px">D-PAD (Celular ou Setas/WASD)</label>
          <div class="dpad">
            <div></div>
            <button onpointerdown="sendKey('K:U')">▲</button>
            <div></div>
            <button onpointerdown="sendKey('K:L')">◀</button>
            <button class="ok-btn" onpointerdown="sendKey('K:OK')">OK</button>
            <button onpointerdown="sendKey('K:R')">▶</button>
            <div></div>
            <button onpointerdown="sendKey('K:D')">▼</button>
            <div></div>
          </div>
          <div class="row" style="justify-content:center;margin-top:8px">
            <button class="chip" onpointerdown="sendKey('K:P')">⏸ Pausa</button>
            <button class="chip" onpointerdown="sendKey('K:M')">🌀 Modo</button>
            <button class="chip" onpointerdown="sendKey('K:ESC')">↩ Menu</button>
          </div>
        </div>

        <div>
          <label style="display:block;text-align:center;margin-bottom:6px">🎵 GENIUS (Teclas 1-4 ou Toque)</label>
          <div class="genius-grid">
            <button id="gp0" class="gpad g0" onpointerdown="sendKey('K:1')">1 · ROSA</button>
            <button id="gp1" class="gpad g1" onpointerdown="sendKey('K:2')">2 · VERDE</button>
            <button id="gp2" class="gpad g2" onpointerdown="sendKey('K:3')">3 · CIANO</button>
            <button id="gp3" class="gpad g3" onpointerdown="sendKey('K:4')">4 · SOL</button>
          </div>
          <div id="iniBox" class="row hidden" style="margin-top:10px">
            <input id="iniInput" type="text" maxlength="3" placeholder="3 iniciais (ex: MCR)" style="text-transform:uppercase" />
            <button class="primary" onclick="sendInitialsMobile()">Salvar 🏆</button>
          </div>
        </div>
      </div>
    </div>
  </div>

  <!-- TAB 4: CUIDADOS DA BUDDY -->
  <div id="panelCare" class="hidden">
    <div class="controls" style="gap:10px">
      <div class="section-head">
        <div>
          <div class="section-title">💖 Cuidados da Buddy</div>
          <div class="section-sub">Banho, comidinha e descanso na telinha 2.8".</div>
        </div>
        <button class="chip" onclick="sendCareAction('GAME:BUDDY', 'Voltou para o rostinho da Buddy')">🌸 Rosto</button>
      </div>
      <div class="action-grid">
        <button class="action-card" style="border-color:#2df0ff" onclick="sendCareAction('CARE:BATH', 'Banho cheiroso com bolhas! 🛁')">
          <span class="ac-ico">🛁</span>
          <span class="ac-title" style="color:#2df0ff">Dar Banho</span>
          <span class="ac-desc">Espuma, bolhas subindo e LED azul-água.</span>
        </button>
        <button class="action-card" style="border-color:#ff5b7e" onclick="sendCareAction('CARE:FEED', 'Hora do lanchinho! 🍓')">
          <span class="ac-ico">🍓</span>
          <span class="ac-title" style="color:#ff85a2">Dar Comidinha</span>
          <span class="ac-desc">Morango, Cupcake, Sorvete ou Bolinho Estrela.</span>
        </button>
        <button class="action-card" style="border-color:#55f5aa" onclick="sendCareAction('CARE:SLEEP', 'Modo Sono / Acordar alternado 🌙')">
          <span class="ac-ico">🌙</span>
          <span class="ac-title" style="color:#55f5aa">Sono / Acordar</span>
          <span class="ac-desc">Sonequinha Zzz com luz noturna suave.</span>
        </button>
        <button class="action-card" style="border-color:#ff6eb9" onclick="sendCareAction('GAME:CARE', 'Menu de Cuidados aberto no ESP32 💖')">
          <span class="ac-ico">📱</span>
          <span class="ac-title" style="color:#ff6eb9">Menu Cuidar ESP32</span>
          <span class="ac-desc">Abre a grade 2×3 de cuidados na telinha.</span>
        </button>
      </div>
      <div id="careStatus" class="status-pill">✨ Toque em um cuidado acima!</div>
    </div>
  </div>

  <!-- TAB 5: FORMAS, CORES E ACESSORIOS -->
  <div id="panelStyle" class="hidden">
    <div class="controls" style="gap:10px">
      <div class="section-head">
        <div>
          <div class="section-title">🎀 Formas, Cores &amp; Acessórios</div>
          <div class="section-sub">Estilo do rostinho, cor do tema e acessórios.</div>
        </div>
        <button class="chip" onclick="sendStyleAction('GAME:BUDDY', 'Mostrando o rostinho da Buddy')">🌸 Rosto</button>
      </div>

      <label>✨ Forma / Tipo do Rostinho:</label>
      <div class="choice-grid">
        <button class="choice-btn" style="border-color:#ff6eb9" onclick="sendStyleAction('STYLE:0', 'Forma: Kawaii 🌸')">🌸 Kawaii</button>
        <button class="choice-btn" style="border-color:#ffd746" onclick="sendStyleAction('STYLE:1', 'Forma: Gatinha 🐱')">🐱 Gatinha</button>
        <button class="choice-btn" style="border-color:#2df0ff" onclick="sendStyleAction('STYLE:2', 'Forma: Estrela ⭐')">⭐ Estrela</button>
        <button class="choice-btn" style="border-color:#c87dff" onclick="sendStyleAction('STYLE:3', 'Forma: Fofinha ☁️')">☁️ Fofinha</button>
      </div>

      <label>🎨 Cor do Tema + LED RGB:</label>
      <div class="choice-grid">
        <button class="choice-btn" style="border-color:#ff6eb9" onclick="sendStyleAction('THEME:0', 'Tema: Rosa 🌸')">🌸 Rosa</button>
        <button class="choice-btn" style="border-color:#55f5aa" onclick="sendStyleAction('THEME:1', 'Tema: Verde 💚')">💚 Verde</button>
        <button class="choice-btn" style="border-color:#2df0ff" onclick="sendStyleAction('THEME:2', 'Tema: Ciano 🩵')">🩵 Ciano</button>
        <button class="choice-btn" style="border-color:#c87dff" onclick="sendStyleAction('THEME:3', 'Tema: Lilás 💜')">💜 Lilás</button>
        <button class="choice-btn" style="border-color:#ffd746" onclick="sendStyleAction('THEME:4', 'Tema: Sol ⭐')">⭐ Sol</button>
      </div>

      <label>👑 Acessórios Mangá:</label>
      <div class="choice-grid">
        <button class="choice-btn" onclick="sendStyleAction('ACC:0', 'Acessório: Clássico ✨')">✨ Clássico</button>
        <button class="choice-btn" onclick="sendStyleAction('ACC:1', 'Acessório: Gatinho 🐱')">🐱 Gatinho</button>
        <button class="choice-btn" onclick="sendStyleAction('ACC:2', 'Acessório: Lacinho 🎀')">🎀 Lacinho</button>
        <button class="choice-btn" onclick="sendStyleAction('ACC:3', 'Acessório: Coroa 👑')">👑 Coroa</button>
        <button class="choice-btn" onclick="sendStyleAction('ACC:4', 'Acessório: Coelho 🐰')">🐰 Coelho</button>
        <button class="choice-btn" onclick="sendStyleAction('ACC:5', 'Acessório: Óculos ⭐')">⭐ Óculos</button>
        <button class="choice-btn" onclick="sendStyleAction('ACC:6', 'Acessório: Sakura 🌸')">🌸 Sakura</button>
      </div>

      <div id="styleStatus" class="status-pill">🎨 Escolha a forma, cor ou acessório da Buddy!</div>
    </div>
  </div>
</div>
<audio id="buddyAudio" preload="none"></audio>
<script>
let activeTab = 'ai';
let piTtsOn = true;
let webTtsOn = true;
let gameState = 'BUDDY';
let sfxOn = true;
let bgmOn = true;
let masterVol = 0.70;
const heldKeys = new Set();

let audioCtx = null;
let bgmTimer = null;
let bgmStep = 0;

function ensureAudio() {
  if (!audioCtx) {
    const AC = window.AudioContext || window.webkitAudioContext;
    if (AC) audioCtx = new AC();
  }
  if (audioCtx && audioCtx.state === 'suspended') audioCtx.resume().catch(() => {});
  return audioCtx;
}
function playTone(fStart, fEnd, dur, type='square', vol=0.25, delay=0) {
  const ctx = ensureAudio();
  if (!ctx || !sfxOn) return;
  const now = ctx.currentTime + delay;
  const osc = ctx.createOscillator();
  const gain = ctx.createGain();
  osc.type = type;
  osc.frequency.setValueAtTime(fStart, now);
  if (fEnd && fEnd !== fStart) osc.frequency.linearRampToValueAtTime(fEnd, now + dur);
  const v = Math.max(0.001, vol * masterVol);
  gain.gain.setValueAtTime(0.001, now);
  gain.gain.linearRampToValueAtTime(v, now + 0.006);
  gain.gain.exponentialRampToValueAtTime(0.001, now + dur);
  osc.connect(gain); gain.connect(ctx.destination);
  osc.start(now); osc.stop(now + dur + 0.02);
}
function playSeq(notes, type='square', vol=0.24) {
  let t = 0;
  for (const [f, d] of notes) {
    if (f > 0) playTone(f, f, d * 0.92, type, vol, t);
    t += d;
  }
}
function flashGeniusPad(idx) {
  const el = document.getElementById('gp' + idx);
  if (!el) return;
  el.classList.add('lit');
  setTimeout(() => el.classList.remove('lit'), 260);
}
function playSfx(name) {
  if (!sfxOn) return;
  if (name === 'GENIUS0') { flashGeniusPad(0); playTone(329.63, 329.63, 0.28, 'triangle', 0.42); return; }
  if (name === 'GENIUS1') { flashGeniusPad(1); playTone(277.18, 277.18, 0.28, 'triangle', 0.42); return; }
  if (name === 'GENIUS2') { flashGeniusPad(2); playTone(440.00, 440.00, 0.28, 'triangle', 0.42); return; }
  if (name === 'GENIUS3') { flashGeniusPad(3); playTone(659.25, 659.25, 0.28, 'triangle', 0.42); return; }
  if (name === 'GENIUS_OK') { playSeq([[523.25,0.07],[659.25,0.07],[783.99,0.07],[1046.5,0.18]], 'square', 0.24); return; }
  if (name === 'GENIUS_FAIL') { playTone(210, 95, 0.48, 'sawtooth', 0.28); return; }
  if (name === 'EAT') { playSeq([[523.25,0.045],[783.99,0.075]], 'square', 0.24); return; }
  if (name === 'DOT1') { playTone(260, 490, 0.06, 'triangle', 0.30); return; }
  if (name === 'DOT2') { playTone(490, 240, 0.06, 'triangle', 0.30); return; }
  if (name === 'BONUS') { playSeq([[523.25,0.055],[659.25,0.055],[783.99,0.055],[1046.5,0.13]], 'square', 0.25); return; }
  if (name === 'POWER') { playTone(240, 880, 0.16, 'square', 0.22); playTone(1174.66, 1174.66, 0.11, 'square', 0.22, 0.17); return; }
  if (name === 'SHRINK') { playTone(1100, 280, 0.16, 'square', 0.22); return; }
  if (name === 'GHOST') { playTone(320, 960, 0.08, 'square', 0.25); playTone(640, 1480, 0.11, 'square', 0.25, 0.08); return; }
  if (name === 'START') { playSeq([[523.25,0.075],[659.25,0.075],[783.99,0.075],[1046.5,0.11],[0,0.025],[783.99,0.07],[1046.5,0.16]], 'square', 0.22); return; }
  if (name === 'CLEAR') { playSeq([[523.25,0.08],[659.25,0.08],[783.99,0.08],[1046.5,0.08],[987.77,0.08],[1046.5,0.22]], 'square', 0.25); return; }
  if (name === 'DIE') { playTone(520, 85, 0.42, 'sawtooth', 0.26); return; }
  if (name === 'RECORD') { playSeq([[587.33,0.08],[739.99,0.08],[880,0.08],[1174.66,0.14],[880,0.07],[1174.66,0.24]], 'square', 0.25); return; }
  if (name === 'PAUSE') { playSeq([[659.25,0.06],[523.25,0.09]], 'square', 0.20); return; }
  if (name === 'CLICK') { playTone(920, 920, 0.028, 'square', 0.16); return; }
}
const BGM_LEAD = [
  523.25,0,622.25,0,783.99,0,622.25,587.33, 523.25,0,466.16,0,392.00,0,466.16,0,
  523.25,0,622.25,0,783.99,0,932.33,0, 1046.5,0,932.33,783.99,622.25,0,587.33,0,
  698.46,0,783.99,0,932.33,0,783.99,698.46, 622.25,0,587.33,0,523.25,0,466.16,0,
  392.00,466.16,523.25,0,622.25,587.33,523.25,0, 466.16,0,392.00,0,466.16,0,587.33,0
];
const BGM_BASS = [
  130.81,130.81,0,130.81,155.56,0,196.00,0, 130.81,130.81,0,130.81,116.54,0,98.00,0,
  130.81,130.81,0,130.81,155.56,0,196.00,0, 207.65,207.65,0,207.65,196.00,0,155.56,0,
  174.61,174.61,0,174.61,155.56,0,130.81,0, 155.56,155.56,0,155.56,130.81,0,116.54,0,
  98.00,98.00,0,98.00,116.54,0,130.81,0, 116.54,116.54,0,98.00,116.54,0,146.83,0
];
function syncBgm() {
  const shouldPlay = sfxOn && bgmOn && (gameState === 'SNAKE' || gameState === 'PAC' || gameState === 'STARS' || gameState === 'RPG');
  if (shouldPlay && !bgmTimer) {
    bgmTimer = setInterval(() => {
      if (!sfxOn || !bgmOn) return;
      const lf = BGM_LEAD[bgmStep % BGM_LEAD.length];
      const bf = BGM_BASS[bgmStep % BGM_BASS.length];
      if (lf > 0) playTone(lf, lf, 0.10, 'square', 0.055);
      if (bf > 0) playTone(bf, bf, 0.11, 'triangle', 0.09);
      bgmStep++;
    }, 125);
  } else if (!shouldPlay && bgmTimer) {
    clearInterval(bgmTimer);
    bgmTimer = null;
  }
}
function toggleSfx() { ensureAudio(); sfxOn=!sfxOn; btnSfx.textContent=sfxOn?'🔊 Som 8-Bit: ON':'🔇 Som 8-Bit: OFF'; btnSfx.classList.toggle('on',sfxOn); if(sfxOn) playSfx('CLICK'); syncBgm(); }
function toggleBgm() { ensureAudio(); bgmOn=!bgmOn; btnBgm.textContent=bgmOn?'🎵 Música: ON':'🎵 Música: OFF'; btnBgm.classList.toggle('on',bgmOn); syncBgm(); }
function setVol(v) { masterVol = Number(v)/100.0; }
function test8Bit() { ensureAudio(); playSfx('START'); arcSfx.textContent='♪ Testando som 8-Bit...'; }

function setTab(t){
  ensureAudio();
  activeTab = t;
  const tabs = [['ai',tAi,panelAi],['dad',tDad,panelDad],['arcade',tArcade,panelArcade],['care',tCare,panelCare],['style',tStyle,panelStyle]];
  for (const [id, btn, panel] of tabs) { btn.classList.toggle('active', t===id); panel.classList.toggle('hidden', t!==id); }
  if (t === 'arcade') sendCmd('SYNC');
}
function sendCareAction(cmd, msg){ ensureAudio(); sendCmd(cmd); if (window.careStatus) careStatus.textContent = '✓ ' + msg; }
function sendStyleAction(cmd, msg){ ensureAudio(); sendCmd(cmd); if (window.styleStatus) styleStatus.textContent = '✓ ' + msg; }
function updateStateUI(mode, score, meta) {
  gameState = mode || 'BUDDY';
  const labels = {
    BUDDY: 'TELA: ROSTO DA BUDDY',
    CARE: 'TELA: CUIDADOS DA BUDDY',
    MENU: 'TELA: LISTA DE JOGOS (ROLAGEM)',
    SNAKE: 'JOGANDO: NEON SNAKE (TAM ' + meta + ')',
    PAC: 'JOGANDO: PAC-NEON (FASE ' + meta + ')',
    GENIUS: 'JOGANDO: GENIUS (NIVEL ' + meta + ')',
    RPG: 'REINO DA BUDDY — RPG (Nv.' + score + ' | ' + meta + 'G)',
    STARS: 'JOGANDO: ESTRELAS (VIDAS ' + meta + ')',
    CHESS: 'XADREZ MEDIEVAL (' + (meta === 1 ? '1P vs Buddy' : (meta === 2 ? '2 Jogadores' : 'Escolha Modo')) + ')',
    CHECKERS: 'DAMA BRASILEIRA (B ' + score + ' x ' + meta + ' V)',
    VELHA: 'JOGANDO: VELHA (' + score + ' x ' + meta + ')',
    ORACLE: 'TELA: CRISTAL MAGICO',
    ABAJUR: 'TELA: ABAJUR ESTRELADO',
    PAUSE: 'JOGO PAUSADO',
    GAMEOVER: 'GAME OVER — INICIAIS OU OK',
    RANKING: 'HALL DA FAMA TOP 5',
  };
  arcMode.textContent = labels[gameState] || ('TELA: ' + gameState);
  arcScore.textContent = (gameState === 'VELHA' || gameState === 'CHECKERS') ? (score + ' x ' + meta)
                       : (gameState === 'CHESS' ? ('JOGADA #' + score)
                       : (gameState === 'RPG' ? ('Nv.' + score + ' · ' + meta + 'G') : ('PTS: ' + score)));
  iniBox.classList.toggle('hidden', gameState !== 'GAMEOVER');
  syncBgm();
}
function connectEvents() {
  const es = new EventSource('/api/events');
  es.onmessage = (e) => {
    try {
      const msg = JSON.parse(e.data);
      if (msg.type === 'SFX') { playSfx(msg.name); arcSfx.textContent = '♪ Som 8-Bit: ' + msg.name; }
      else if (msg.type === 'STATE') updateStateUI(msg.mode, msg.score, msg.meta);
      else if (msg.type === 'CONN') {
        bSerial.textContent = msg.ok ? ('ESP32: ' + msg.port + ' OK') : 'ESP32: off';
        bSerial.className = 'badge ' + (msg.ok ? 'ok' : 'warn');
      }
    } catch (err) {}
  };
  es.onerror = () => { setTimeout(() => { es.close(); connectEvents(); }, 2500); };
}
function sendKey(cmd) { ensureAudio(); fetch('/api/key', {method:'POST', headers:{'Content-Type':'application/json'}, body:JSON.stringify({cmd})}); }
function launchGame(g) { ensureAudio(); sendCmd('GAME:' + g); }
async function sendInitialsMobile() {
  const val = (iniInput.value || '').toUpperCase().replace(/[^A-Z]/g, '').slice(0, 3);
  if (!val) return;
  for (const ch of val) await fetch('/api/key', {method:'POST', headers:{'Content-Type':'application/json'}, body:JSON.stringify({cmd:'K:C:' + ch})});
  await fetch('/api/key', {method:'POST', headers:{'Content-Type':'application/json'}, body:JSON.stringify({cmd:'K:OK'})});
  iniInput.value = '';
}
document.addEventListener('keydown', (e) => {
  if (activeTab !== 'arcade') return;
  const tag = (document.activeElement && document.activeElement.tagName) || '';
  if (tag === 'INPUT' || tag === 'TEXTAREA' || tag === 'SELECT') return;
  const k = e.key.toLowerCase();
  if (k === 'f1') { e.preventDefault(); toggleSfx(); return; }
  if (k === 'f2') { e.preventDefault(); toggleBgm(); return; }
  if (heldKeys.has(k)) { if (['arrowup','arrowdown','arrowleft','arrowright',' '].includes(k)) e.preventDefault(); return; }
  heldKeys.add(k);
  if (gameState === 'GAMEOVER') {
    if (/^[a-z]$/.test(k)) { e.preventDefault(); sendKey('K:C:' + k.toUpperCase()); return; }
    if (k === 'backspace') { e.preventDefault(); sendKey('K:BS'); return; }
  }
  const map = { arrowup:'K:U', w:'K:U', arrowdown:'K:D', s:'K:D', arrowleft:'K:L', a:'K:L', arrowright:'K:R', d:'K:R', enter:'K:OK', ' ':'K:OK', p:'K:P', escape:'K:ESC', m:'K:M', '1':'K:1', '2':'K:2', '3':'K:3', '4':'K:4' };
  if (map[k]) { e.preventDefault(); sendKey(map[k]); }
});
document.addEventListener('keyup', (e) => heldKeys.delete(e.key.toLowerCase()));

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
  } else fallbackSpeech(text);
}
function fallbackSpeech(text){
  if (!('speechSynthesis' in window)) return;
  try { window.speechSynthesis.cancel(); const u = new SpeechSynthesisUtterance(text.replace(/<3|:3/g, '')); u.lang = 'pt-BR'; u.pitch = 1.2; u.rate = 1.05; window.speechSynthesis.speak(u); } catch(e){}
}
async function refreshStatus(){
  try{
    const j = await (await fetch('/api/status')).json();
    bSerial.textContent = j.serial_ok ? ('ESP32: '+j.port+' OK') : 'ESP32: off';
    bSerial.className = 'badge '+(j.serial_ok?'ok':'warn');
    bAi.textContent = (j.ollama_ok || j.gemini_ok) ? 'IA: pronta' : 'IA: offline';
    bAi.className = 'badge '+((j.ollama_ok||j.gemini_ok)?'ok':'warn');
    if (j.state) updateStateUI(j.state.mode, j.state.score, j.state.meta);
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
function toggleWebTts(){ webTtsOn = !webTtsOn; btnWebTts.textContent = webTtsOn ? '📱 Voz Aqui: ON' : '📱 Voz Aqui: OFF'; btnWebTts.classList.toggle('on', webTtsOn); }
async function setVoice(){ await fetch('/api/voice', {method:'POST', headers:{'Content-Type':'application/json'}, body:JSON.stringify({preset:voiceSel.value})}); testVoice(); }
async function testVoice(){
  const txt = 'Oi Maria Clara! Eu sou a sua amiguinha Buddy! Vamos brincar?';
  const j = await (await fetch('/api/say', {method:'POST', headers:{'Content-Type':'application/json'}, body:JSON.stringify({text:txt, mood:'STARRY'})})).json();
  playBrowserVoice(txt, j.has_mp3);
}
function startMic(){
  const SR = window.SpeechRecognition || window.webkitSpeechRecognition;
  if (!SR || (!location.protocol.startsWith('https') && location.hostname !== 'localhost' && location.hostname !== '127.0.0.1')) {
    alert('No celular, toque na caixa de texto e use o microfone do próprio teclado!');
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
    else { addMsg('buddy', '🌸 Buddy ['+j.mood+']', j.reply); playBrowserVoice(j.reply, j.has_mp3); }
  }catch(e){ addMsg('buddy', '⚠️ Erro', 'Falha de conexao.'); }
  btnAi.disabled=false; aiInput.focus();
}
async function sendDirect(){
  const text = dadInput.value.trim(); if (!text) return;
  const j = await (await fetch('/api/say', {method:'POST', headers:{'Content-Type':'application/json'}, body:JSON.stringify({text, mood:dadMood.value})})).json();
  playBrowserVoice(text, j.has_mp3);
  dadInput.value='';
}
async function sendCmd(cmd){ await fetch('/api/cmd', {method:'POST', headers:{'Content-Type':'application/json'}, body:JSON.stringify({cmd})}); }
async function clearChat(){ await fetch('/api/clear', {method:'POST'}); chatBox.innerHTML='<div class="msg buddy"><div class="meta">🌸 Buddy</div>Conversa limpinha! :3</div>'; }

connectEvents();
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
        elif self.path == "/api/events":
            self.send_response(200)
            self.send_header("Content-Type", "text/event-stream; charset=utf-8")
            self.send_header("Cache-Control", "no-cache")
            self.send_header("Connection", "keep-alive")
            self.end_headers()
            q = events.subscribe()
            try:
                init = json.dumps({"type": "STATE", **buddy.last_state}, ensure_ascii=False)
                self.wfile.write(f"data: {init}\n\n".encode("utf-8"))
                self.wfile.flush()
                while True:
                    try:
                        payload = q.get(timeout=15)
                        self.wfile.write(f"data: {payload}\n\n".encode("utf-8"))
                        self.wfile.flush()
                    except queue.Empty:
                        self.wfile.write(b": keepalive\n\n")
                        self.wfile.flush()
            except Exception:
                pass
            finally:
                events.unsubscribe(q)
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
                "serial_ok": buddy.connected and (ping.startswith("PONG") or ping == "SENT"),
                "port": buddy.port_name or "/dev/ttyUSB0",
                "ollama_ok": ollama_ok,
                "gemini_ok": bool(GEMINI_API_KEY),
                "models": models,
                "pi_tts_enabled": pi_tts_enabled,
                "state": buddy.last_state,
            })
        else:
            self.send_error(404)

    def do_POST(self):
        global pi_tts_enabled, current_voice_preset
        length = int(self.headers.get("Content-Length", "0"))
        data = json.loads(self.rfile.read(length).decode("utf-8")) if length > 0 else {}

        if self.path == "/api/key":
            cmd = (data.get("cmd") or "").strip()
            ok = buddy.send_fast(cmd) if cmd else False
            self._send_json({"ok": ok})

        elif self.path == "/api/chat":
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
    print("=== Buddy da Maria Clara v5.0 Arcade (Raspberry Pi 4) ===")
    print(f"Acesse no celular ou PC: http://{ip}:{PORT}")
    ThreadingHTTPServer((HOST, PORT), Handler).serve_forever()
