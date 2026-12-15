import json
import re
import sys
import threading
import time
import urllib.request
import urllib.error
import webbrowser
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import serial
import serial.tools.list_ports

HOST = "127.0.0.1"
PORT = 8765
OLLAMA_URL = "http://127.0.0.1:11434"
DEFAULT_MODEL = "llama3:latest"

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

MOOD_MAP = {
    "FELIZ": "HAPPY",
    "HAPPY": "HAPPY",
    "CARINHO": "HAPPY",
    "ESTRELAS": "STARRY",
    "STARRY": "STARRY",
    "RISADA": "GIGGLE",
    "GIGGLE": "GIGGLE",
    "BEIJO": "KISS",
    "KISS": "KISS",
    "VERGONHA": "SHY",
    "SHY": "SHY",
    "SURPRESO": "SURPRISED",
    "SURPRISED": "SURPRISED",
    "PULO": "JUMP",
    "JUMP": "JUMP",
    "PISCADA": "WINK",
    "WINK": "WINK",
    "SONO": "SLEEP",
    "SLEEP": "SLEEP",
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


def list_ollama_models():
    try:
        req = urllib.request.Request(f"{OLLAMA_URL}/api/tags")
        with urllib.request.urlopen(req, timeout=3) as resp:
            data = json.loads(resp.read().decode("utf-8"))
            models = [m["name"] for m in data.get("models", [])]
            # Put faster llama3 first by default so Maria Clara gets snappy replies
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
        tag = m.group(1).upper()
        mood_key = MOOD_MAP.get(tag, "HAPPY")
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
<title>Buddy da Maria Clara - Chat IA</title>
<style>
  :root {
    --bg: #140f1d;
    --card: #1f172d;
    --pink: #ff6eb9;
    --mint: #55f5aa;
    --gold: #ffd746;
    --text: #fff7fc;
    --muted: #b9a7cf;
  }
  * { box-sizing: border-box; font-family: 'Segoe UI', system-ui, sans-serif; }
  body {
    margin: 0; background: radial-gradient(circle at top, #28173b, var(--bg));
    color: var(--text); min-height: 100vh; display: flex; justify-content: center; padding: 18px;
  }
  .app {
    width: 100%; max-width: 720px; background: var(--card);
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
    background: #261c38; color: var(--muted); font-weight: 700; cursor: pointer; transition: .15s;
  }
  .tab.active { border-color: var(--pink); color: var(--text); background: #381d45; }

  .chat-box {
    height: 310px; overflow-y: auto; background: #120d1a; border-radius: 16px;
    padding: 14px; border: 1px solid #33224a; display: flex; flex-direction: column; gap: 10px;
  }
  .msg { max-width: 82%; padding: 10px 14px; border-radius: 16px; line-height: 1.4; font-size: 0.96rem; }
  .msg.user { align-self: flex-end; background: #3c1f4d; border: 1px solid var(--pink); }
  .msg.buddy { align-self: flex-start; background: #17332a; border: 1px solid var(--mint); }
  .msg .meta { font-size: 0.72rem; color: var(--muted); margin-bottom: 3px; font-weight: 700; }

  .row { display: flex; gap: 8px; align-items: center; flex-wrap: wrap; }
  input[type=text], select {
    flex: 1; padding: 12px 14px; border-radius: 14px; border: 2px solid #3c2957;
    background: #140f1d; color: var(--text); font-size: 0.98rem; outline: none;
  }
  input[type=text]:focus, select:focus { border-color: var(--mint); }
  button.primary {
    padding: 12px 20px; border-radius: 14px; border: none; font-weight: 800;
    background: linear-gradient(135deg, var(--pink), #ff4d9e); color: #1a0c18; cursor: pointer;
  }
  button.primary:disabled { opacity: 0.5; cursor: wait; }
  button.chip {
    padding: 7px 12px; border-radius: 12px; border: 1px solid #493469;
    background: #271d38; color: var(--text); cursor: pointer; font-size: 0.84rem; font-weight: 600;
  }
  button.chip:hover { border-color: var(--mint); color: var(--mint); }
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
    <button id="tDad" class="tab" onclick="setTab('dad')">💌 Recadinho Mágico (Direto na Tela)</button>
  </div>

  <div id="panelAi">
    <div class="row" style="margin-bottom:10px">
      <select id="modelSel" style="max-width:240px"></select>
      <button class="chip" onclick="clearChat()">🧹 Nova conversa</button>
    </div>
    <div id="chatBox" class="chat-box">
      <div class="msg buddy">
        <div class="meta">🌸 Buddy</div>
        Oi Maria Clara! Escreve aqui embaixo para conversar comigo — eu vou responder na minha telinha! :3
      </div>
    </div>
    <div class="row" style="margin-top:10px">
      <input id="aiInput" type="text" placeholder="Escreva para o Buddy... (ex: Oi Buddy! Me conta uma curiosidade de gatinho)" onkeydown="if(event.key==='Enter') sendAi()" />
      <button id="btnAi" class="primary" onclick="sendAi()">Enviar ✨</button>
    </div>
  </div>

  <div id="panelDad" class="hidden">
    <div class="controls" style="gap:12px">
      <label>Escolha a carinha do Buddy:</label>
      <select id="dadMood">
        <option value="HAPPY">💖 Feliz / Carinho (^ ^)</option>
        <option value="STARRY">⭐ Olhos de Estrela (★ ★)</option>
        <option value="KISS">😘 Beijinho com Coração Gigante</option>
        <option value="GIGGLE">😂 Risadinha (&gt; &lt;)</option>
        <option value="JUMP">🎉 Pulinho Uhuuu!</option>
        <option value="WINK">😉 Piscadinha Mangá</option>
        <option value="SHY">😳 Envergonhado (&gt;///&lt;)</option>
        <option value="SURPRISED">😮 Surpreso</option>
        <option value="SLEEP">🌙 Boa noite / Soninho</option>
      </select>
      <label>Escreva o recadinho que vai aparecer no balãozinho da tela 2.8":</label>
      <div class="row">
        <input id="dadInput" type="text" placeholder="Ex: Maria Clara, o papai te ama muito! Hora do lanche!" onkeydown="if(event.key==='Enter') sendDirect()" />
        <button class="primary" onclick="sendDirect()">Mostrar na Tela 💌</button>
      </div>
    </div>
  </div>

  <div class="controls">
    <label>🎨 Atalhos rápidos na telinha:</label>
    <div class="row">
      <button class="chip" onclick="sendTheme(0)">🌸 Rosa</button>
      <button class="chip" onclick="sendTheme(1)">💚 Verde</button>
      <button class="chip" onclick="sendTheme(2)">🩵 Ciano</button>
      <button class="chip" onclick="sendTheme(3)">💜 Lilás</button>
      <button class="chip" onclick="sendTheme(4)">⭐ Sol</button>
      <span style="width:8px"></span>
      <button class="chip" onclick="sendAcc(1)">🐱 Gatinho</button>
      <button class="chip" onclick="sendAcc(2)">🎀 Lacinho</button>
      <button class="chip" onclick="sendAcc(3)">👑 Coroinha</button>
      <button class="chip" onclick="sendAcc(4)">🐰 Coelhinho</button>
      <button class="chip" onclick="sendAcc(5)">⭐ Óculos</button>
      <button class="chip" onclick="sendAcc(6)">🌸 Sakura</button>
      <button class="chip" onclick="sendAcc(0)">✨ Clássico</button>
    </div>
  </div>
</div>

<script>
function setTab(t) {
  document.getElementById('tAi').classList.toggle('active', t === 'ai');
  document.getElementById('tDad').classList.toggle('active', t === 'dad');
  document.getElementById('panelAi').classList.toggle('hidden', t !== 'ai');
  document.getElementById('panelDad').classList.toggle('hidden', t !== 'dad');
}

function addMsg(who, meta, text) {
  const box = document.getElementById('chatBox');
  const d = document.createElement('div');
  d.className = 'msg ' + who;
  d.innerHTML = '<div class="meta">' + meta + '</div>' + text.replace(/</g,'&lt;');
  box.appendChild(d);
  box.scrollTop = box.scrollHeight;
}

async function refreshStatus() {
  try {
    const r = await fetch('/api/status');
    const j = await r.json();
    const bs = document.getElementById('bSerial');
    bs.textContent = j.serial_ok ? ('ESP32: ' + j.port + ' OK') : 'ESP32: desconectado';
    bs.className = 'badge ' + (j.serial_ok ? 'ok' : 'warn');
    const bo = document.getElementById('bOllama');
    bo.textContent = j.ollama_ok ? 'Ollama: online' : 'Ollama: offline';
    bo.className = 'badge ' + (j.ollama_ok ? 'ok' : 'warn');
    const sel = document.getElementById('modelSel');
    if (sel.options.length === 0 && j.models) {
      j.models.forEach(m => {
        const o = document.createElement('option');
        o.value = m; o.textContent = 'IA: ' + m;
        sel.appendChild(o);
      });
    }
  } catch (e) {}
}

async function sendAi() {
  const inp = document.getElementById('aiInput');
  const btn = document.getElementById('btnAi');
  const text = inp.value.trim();
  if (!text) return;
  inp.value = '';
  btn.disabled = true;
  addMsg('user', '💖 Maria Clara', text);
  try {
    const r = await fetch('/api/chat', {
      method: 'POST',
      headers: {'Content-Type': 'application/json'},
      body: JSON.stringify({text, model: document.getElementById('modelSel').value})
    });
    const j = await r.json();
    if (j.error) addMsg('buddy', '⚠️ Aviso', j.error);
    else addMsg('buddy', '🌸 Buddy [' + j.mood + ']', j.reply);
  } catch (e) {
    addMsg('buddy', '⚠️ Erro', 'Nao consegui falar com o servidor local.');
  }
  btn.disabled = false;
  inp.focus();
}

async function sendDirect() {
  const inp = document.getElementById('dadInput');
  const text = inp.value.trim();
  if (!text) return;
  const mood = document.getElementById('dadMood').value;
  await fetch('/api/say', {
    method: 'POST',
    headers: {'Content-Type': 'application/json'},
    body: JSON.stringify({text, mood})
  });
  inp.value = '';
}

async function sendTheme(i) {
  await fetch('/api/cmd', {method:'POST', headers:{'Content-Type':'application/json'}, body: JSON.stringify({cmd:'THEME:' + i})});
}
async function sendAcc(i) {
  await fetch('/api/cmd', {method:'POST', headers:{'Content-Type':'application/json'}, body: JSON.stringify({cmd:'ACC:' + i})});
}
async function clearChat() {
  await fetch('/api/clear', {method:'POST'});
  document.getElementById('chatBox').innerHTML = '<div class="msg buddy"><div class="meta">🌸 Buddy</div>Conversa limpinha! Sobre o que vamos falar agora? :3</div>';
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
                self._send_json({"mood": mood_key, "reply": reply, "ack": ack})
            except Exception as exc:
                buddy.send_cmd("SAY:SURPRISED|Ops! Nao consegui falar com o Ollama agora.")
                self._send_json({"error": f"Erro ao consultar Ollama: {exc}"}, 500)

        elif self.path == "/api/say":
            text = (data.get("text") or "").strip()
            mood_key = (data.get("mood") or "HAPPY").upper()
            ack = buddy.send_cmd(f"SAY:{mood_key}|{text}")
            self._send_json({"ok": True, "ack": ack})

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
    print(f"=== Chat IA do Buddy da Maria Clara ===")
    print(f"Abra no navegador: http://{HOST}:{PORT}")
    print("Mantenha esta janela aberta enquanto conversa com o Buddy.")
    server = ThreadingHTTPServer((HOST, PORT), Handler)
    if "--open" in sys.argv:
        threading.Timer(0.5, lambda: webbrowser.open(f"http://{HOST}:{PORT}")).start()
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        print("\nEncerrado.")
