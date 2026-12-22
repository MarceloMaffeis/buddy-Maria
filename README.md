# 🌸 Buddy da Maria Clara v5.0 Arcade Edition (ESP32-S3 + TFT 2.8" + Chat IA + Arcade)

Amiguinha virtual estilo **Mangá / Kawaii** rodando a **~33 FPS sem piscar** (framebuffer tela cheia `240×320` na PSRAM de 8 MB) no **ESP32-S3 N16R8**, agora unificada com um **Console Arcade 8-Bit completo**, controle por **toque, teclado do PC ou celular**, **som 8-bit chiptune em tempo real** e **Chat IA com voz** no **Windows (Ollama)** ou **Raspberry Pi 4 (Ollama / Gemini + Celular)**.

---

## ✨ Recursos da v5.0 Arcade Edition

* **Rostinho Mangá Interativo (33 FPS na PSRAM):**
  * 👆 **Arrastar para CIMA:** Pulinho animado (`Uhuuu!`) com olhos de estrela `★ ★`
  * 👇 **Arrastar para BAIXO:** Cafuné com olhinhos em arco feliz `^ ^` e chuva de corações
  * 👈👉 **Arrastar para o LADO:** Piscadinha mangá + troca entre **7 acessórios** (*Clássico, Gatinho 🐱, Lacinho 🎀, Coroinha 👑, Coelhinho 🐰, Óculos de Estrela ⭐, Flor Sakura 🌸*)
  * ✌️ **Dois toques rápidos:** Beijinho com coração gigante subindo na tela
  * 🤗 **Segurar o dedo no rosto:** Carinha envergonhada (`> /// <`)
  * 🌀 **Desenhar círculos no rosto:** Olhinhos em espiral girando (`@ @`)
* **Tela Inicial limpa com 2 botões grandes embaixo:**
  * 💖 **`CUIDAR`** — abre a tela **Cuidados da Buddy (grade 2×3)** com:
    1. 🛁 **Banho** (animação espumosa com bolhas de sabão subindo pela tela + LED azul-água)
    2. 🍓 **Comida** (4 docinhos: *Morango, Cupcake Rosa, Sorvete de Menta e Bolinho Estrela*)
    3. 🎨 **Cor** (5 temas sincronizados com o LED RGB: *Rosa, Verde, Ciano, Lilás e Sol*)
    4. ✨ **Tipo** (4 estilos de rostinho salvos na NVS: *Kawaii, Gatinha com bigodinhos, Estrela e Fofinha*)
    5. 🎀 **Acessório** (7 acessórios mangá)
    6. 🌙 **Sono / Acordar** (`Zzz` + luz noturna suave)
  * 🎮 **`JOGOS`** — abre a **Lista Vertical Rolável de Jogos e Atividades** (botões grandes um embaixo do outro, arraste com o dedo ou use `↑`/`↓` no teclado com barra de rolagem lateral):
  1. 🐍 **NEON SNAKE (Tela cheia):** Cobrinha interpolada com modo **Portal** ou **Parede**, Estrela Dourada bônus (+50) e power-ups (*2X Fever*, *Slow-Mo* e *Shrink*).
  2. 👻 **PAC-NEON (Tela cheia):** Labirinto 15×16 com túnel warp, 4 fantasmas com IA distinta, Power Pellets, combo de pontos, frutas bônus e múltiplas fases.
  3. 🎵 **GENIUS (Sequência Musical):** 4 quadrantes luminosos sincronizados com o **LED RGB (`GPIO 48`)**, **4 notas musicais reais**, velocidade progressiva, controle por toque ou teclas `1/2/3/4`/setas e recorde no Ranking.
  4. ⚔️ **REINO DA BUDDY (RPG de Aventura 16-Bit):** Explore 4 mapas interligados (*Vila Mágica, Floresta Encantada, Caverna de Cristal e Castelo do Dragão*), enfrente batalhas por turnos (*Atacar, Magia, Poção, Fugir*) contra 5 monstros + Chefe Dragão Sombrio, suba de nível, abra 7 baús de tesouro, visite a Fonte de Cura e a Loja de Espadas/Armaduras, com **save automático na memória NVS**!
  5. ♟️ **Xadrez Medieval (1P vs IA ou 2 Jogadores):** Tabuleiro 8×8 de madeira, peças com silhueta medieval (Rei, Rainha, Bispo, Cavalo, Torre e Peão), todas as regras oficiais (roque, *en passant*, promoção com escolha de peça, xeque, xeque-mate e afogamento) e IA Alpha-Beta (Fácil/Médio) ou modo 2 Jogadores local.
  6. 🔴 **Jogo de Dama Brasileira (1P vs IA ou 2 Jogadores):** Tabuleiro 8×8 com captura obrigatória, capturas múltiplas em cadeia, captura para trás e Dama voadora coroada, com modo 1P (Fácil/Médio) ou 2 Jogadores local.
  7. ⭐ **Pegue as Estrelas (Arcade):** 3 vidas, estrelas/corações caindo, cestinha controlável por toque ou teclado (`←`/`→`) e recorde no Ranking.
  8. ⭕ **Jogo da Velha (`♥` vs `★`):** Placar de vitórias, toque ou cursor por teclado.
  9. 🔮 **Cristal das Respostas Mágicas (Oráculo):** Consulte por toque ou `Enter`.
  10. 🌙 **Abajur Céu Estrelado:** Estrelas cadentes + luz noturna RGB com 4 paletas.
  11. 🏆 **Hall da Fama Top 5:** Ranking persistente na NVS com seletor de 3 iniciais para **Snake, Pac-Neon, Genius e Estrelas**.
* **Painel Web Unificado em 5 Telas Separadas (PC, Raspberry Pi 4 e Celular):**
  * **Tela `✨ Chat IA`:** conversa com voz infantil/kawaii (`edge-tts`, 4 estilos), microfone e balão de fala na tela 2.8".
  * **Tela `🎮 Jogos`:** abre qualquer um dos 11 jogos (incluindo RPG, Xadrez, Dama, Snake, Pac-Neon e Genius), exibe placar ao vivo, captura o **teclado** (`Setas`/`WASD`, `1-4`, `Enter`/`Espaço`, `P`/`ESC`, `M`), traz **D-Pad + pads Genius touch para celular** e toca **efeitos sonoros 8-bit chiptune + notas do Genius + música de fundo** via Web Audio em tempo real!
  * **Tela `💖 Cuidados`:** área dedicada com cartões grandes para dar **Banho**, **Comidinha**, **Sono/Acordar** ou abrir o menu Cuidar direto no ESP32-S3.
  * **Tela `🎀 Formas`:** área dedicada para personalizar a **Forma/Tipo do Rostinho** (*Kawaii, Gatinha, Estrela, Fofinha*), **Cor do Tema + LED RGB** (5 cores) e **Acessórios Mangá** (7 opções).
  * **Tela `💌 Recado`:** envia recadinhos diretos com expressão escolhida e voz para a telinha.

---

## 🔧 Hardware e Pinagem Confirmada

* **Placa:** `UICPAL ESP32-S3-N16R8` (16 MB Flash QIO + 8 MB PSRAM OPI)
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

---

## 💬🎮 Como Usar no Windows (PC)

1. Conecte o Buddy via cabo USB-C na porta **USB2**.
2. Dê dois cliques em `Abrir_Chat_Buddy.bat` (inicia o Ollama automaticamente se necessário e abre **http://127.0.0.1:8765**).
3. Use a aba **`✨ Chat IA`** para conversar ou **`🎮 Jogos & Teclado`** para jogar com teclado e som 8-bit!

---

## 🍓 Como Instalar ou Atualizar no Raspberry Pi 4 (Celular + Pi)

**Primeira instalação:**
```bash
git clone https://github.com/MarceloMaffeis/buddy-Maria.git
cd buddy-Maria/raspberry_pi
chmod +x instalar_pi.sh
./instalar_pi.sh
sudo reboot
```

**Para atualizar um Raspberry Pi que já tinha a v4.0:**
```bash
cd ~/buddy-Maria
git pull
sudo systemctl restart buddy-maria-clara
```

Depois abra **`http://IP_DO_PI:8765`** no celular ou navegador do Pi!
