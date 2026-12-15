# 🌸 Buddy da Maria Clara (ESP32-S3 + Tela 2.8" TFT + Chat IA)

Amiguinho virtual estilo **Mangá / Kawaii** rodando a **30 FPS sem piscar** (com duplo *framebuffer* na PSRAM de 8 MB) no **ESP32-S3 N16R8**, com gestos por toque na tela, acessórios mangá, lousinha de desenho, minijogos, modo abajur e integração com **IA local (Ollama)** ou **Raspberry Pi 4**.

---

## ✨ Recursos da v4.0 Deluxe

* **Rostinho Mangá Interativo (30 FPS na PSRAM):**
  * 👆 **Arrastar para CIMA:** Pulinho animado (`Uhuuu!`) com olhos de estrela `★ ★`
  * 👇 **Arrastar para BAIXO:** Cafuné com olhinhos em arco feliz `^ ^` e chuva de corações
  * 👈👉 **Arrastar para o LADO:** Piscadinha mangá + troca entre **7 acessórios** (*Clássico, Gatinho 🐱, Lacinho 🎀, Coroinha 👑, Coelhinho 🐰, Óculos de Estrela ⭐, Flor Sakura 🌸*)
  * ✌️ **Dois toques rápidos:** Beijinho com coração gigante subindo na tela
  * 🤗 **Segurar o dedo no rosto:** Carinha envergonhada (`> /// <`)
  * 🌀 **Desenhar círculos no rosto:** Olhinhos em espiral girando (`@ @`)
* **4 Botões na barra inferior:**
  * 🍓 **`COMER`** — Cardápio rotativo com 4 docinhos (*Morango, Cupcake Rosa, Sorvete de Menta e Bolinho Estrela*)
  * 💖 **`COR`** — 5 temas (*Rosa, Verde, Ciano, Lilás e Sol*) sincronizados com o **LED RGB (`GPIO 48`)**
  * ⭐ **`MENU`** — 6 atividades interativas:
    1. **Pegue as Estrelas** (com recorde salvo)
    2. **Lousinha Mágica de Desenho** (6 cores + carimbos ❤️ e ⭐)
    3. **Jogo da Velha contra o Buddy** (`♥` vs `★`)
    4. **Memória das Cores (*Simon*)** sincronizada com o LED RGB
    5. **Cristal das Respostas Mágicas** (Oráculo sim/não)
    6. **Abajur Céu Estrelado** (estrelas cadentes + luz noturna RGB)
  * 🌙 **`SONO`** — Modo sonequinha com `Zzz` e LED suave
* **Memória Persistente (NVS):** salva automaticamente cor favorita, acessório, nível de amizade (`Nv.`) e recordes — pode desligar e ligar na tomada quando quiser!
* **Chat IA Local (USB + Ollama):** conversa por texto com balãozinho de fala estilo mangá na tela 2.8", além de modo **Recadinho Mágico** direto para a tela.

---

## 🔧 Hardware e Pinagem Confirmada

* **Placa:** `UICPAL ESP32-S3-N16R8` (16 MB Flash QIO + 8 MB PSRAM OPI, 42 pinos nos soquetes **pretos** da expansão)
* **Expansão:** `Goouuu ESP32-S3扩展板 V1.3`
* **Display:** `2.8" TFT SPI 240x320` (`ILI9341` + touch resistivo `XPT2046`)
* **Porta USB:** `USB2` (ponte CH340, a mais próxima da tela vermelha)

| Periférico | Sinal | GPIO (ESP32-S3) |
| :--- | :--- | :--- |
| **TFT `ILI9341` (HSPI)** | `CS` / `RST` / `DC` | `14` / `21` / `47` |
| **TFT `ILI9341` (HSPI)** | `MOSI` / `SCK` / `MISO` | `45` / `3` / `46` |
| **Touch `XPT2046` (FSPI)** | `T_CS` / `T_CLK` / `T_DIN` / `T_DO` | `1` / `42` / `2` / `41` |
| **LED RGB (WS2812B)** | Dados | `48` |
| **Botão BOOT** | Entrada (ativo LOW) | `0` |

---

## 💻 Como Compilar e Gravar no ESP32-S3 (PlatformIO)

```bash
pio run -t upload
```

*(Ajuste `upload_port` em `platformio.ini` se a porta COM mudar no seu computador.)*

---

## 💬 Como Usar o Chat IA no Windows (Ollama)

1. Conecte o Buddy via cabo USB-C na porta **USB2**.
2. Certifique-se de que o [Ollama](https://ollama.com) está rodando com um modelo instalado (ex.: `llama3:latest` ou `gemma4:12b`).
3. Execute:
   ```bash
   python buddy_chat.py --open
   ```
   Ou dê dois cliques em `Abrir_Chat_Buddy.bat` e acesse **http://127.0.0.1:8765**.

---

## 🍓 Como Rodar no Raspberry Pi 4 (com acesso pelo celular + voz!)

No terminal do Raspberry Pi OS (64-bit), basta rodar:

```bash
git clone https://github.com/MarceloMaffeis/buddy-Maria.git
cd buddy-Maria/raspberry_pi
chmod +x instalar_pi.sh
./instalar_pi.sh
sudo reboot
```

Depois conecte o ESP32-S3 (porta `USB2`) na USB do Raspberry Pi e abra `http://IP_DO_PI:8765` no celular.  
Veja todos os detalhes e dicas em [`raspberry_pi/GUIA_RASPBERRY_PI.md`](raspberry_pi/GUIA_RASPBERRY_PI.md).
