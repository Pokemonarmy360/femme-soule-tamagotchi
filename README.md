<p align="center">
  <img src="https://github.com/user-attachments/assets/2c24ea09-3f4a-41ed-9dbe-d77b668d43fc" alt="Femme Soule ESP32 Wi-Fi Tamagotchi v1.0.0 — Drunken Goddess Reflux" width="100%" />
</p>

<h1 align="center">Femme Soule — ESP32 Wi-Fi Tamagotchi (v1.0.0)</h1>

<p align="center">
  An interactive <strong>Portrait (240×320)</strong> desk-companion Tamagotchi inspired by <strong>Femme Soule</strong> from <em>Drunken Goddess Reflux</em> (<em>Pukey Goddess Shot Trick</em>), running on <strong>ESP32-C5</strong> or <strong>ESP32-S3</strong> (<code>8 MB PSRAM / 32 MB Flash</code>) + any <strong>2.8" ILI9341 SPI TFT + XPT2046 Touch</strong>.<br>
  <strong>Touch-first (no buttons needed)</strong> · <strong>53 animated clips</strong> · <strong>16 badges</strong> · <strong>Bar Shop</strong> · <strong>30 FPS boot intro</strong> · <strong>WS2812 RGB</strong> · <strong>Live Web Companion</strong>
</p>

---

## Download & Install (Release ZIP — Recommended)

Everything needed to compile and upload is packaged inside the **`v1.0.0` Release ZIP** *(no loose header browsing)*:

1. Open the **[Releases](../../releases)** tab on the right side of this repository.
2. Download **`femme-soule-tamagotchi-v1.0.0.zip`** and extract it completely.
3. Open **`FemmeSoule_Tamagotchi_WiFi/FemmeSoule_Tamagotchi_WiFi.ino`** in **Arduino IDE** (`animations_data.h`, `boot_intro.h`, `mini_font.h`, `partitions.csv`, and blank `secrets.h` load automatically in the same folder!).
4. Match your wiring & **Tools** settings below, then click **Upload (→)**.

> *Cloning or downloading the repository directly? Copy `secrets.example.h` to `secrets.h` (leave SSID/password blank to set up Wi-Fi later via Hotspot or screen).*  
> *Note: Earlier beta iterations were consolidated into this polished **v1.0.0** public release.*

---

## How the UI Looks

<p align="center">
  <img src="https://github.com/user-attachments/assets/2aca141d-0d61-4ce6-acfb-441ad6936a73" alt="FemmeSoule TAMAGOTCHI Portrait 240×320 UI Preview" width="320" />
</p>

<p align="center">
  <sub>Portrait <code>240×320</code> Home Screen — top status bar &amp; giant <code>SET / MENU</code> tab, animated stage, Game Boy-style dialogue box, neon <code>MOOD / TIPSY / ENGY</code> bars, and touch-first <code>SHOT / H2O / GAME / NAP</code> buttons (plus optional 4 physical buttons).</sub>
</p>

---

## Highlights (v1.0.0)

- **Full-Screen `240×320` Power-On Boot Intro (`boot_intro.h`):** plays an `8.6 s` `@ 30 FPS` Portrait intro (`168` unique / `258` timeline frames, logo baked in) right after the calibration check using a temporary PSRAM single-blit buffer (`0 B` idle RAM cost!). Tap screen or press `BOOT` after `0.4 s` to skip; replay anytime via Serial `intro`.
- **Smooth PSRAM Single-Blit Engine:** decodes `RGB565_BIG_ENDIAN` JPEGs into a `90 KB` PSRAM framebuffer and flushes the whole `240×188` stage in **one SPI transfer** (safe direct-SPI fallback if PSRAM is off). Zero-flicker achievement toasts & incremental 1-character Game Boy typewriter (`mini_font.h`).
- **3-Bar Correlated Mood & Idle Engine (`9` Looping Idle States):**
  - `mood < 30% & tipsy >= 75%` → **`Demon Stare`** · `mood < 30%` *(incl. `0%`)* → **`Burn.` Yandere** *(stubborn until cheered up!)*
  - `tipsy >= 90% & mood <= 76%` → **`Thirsty~`** *(boosted `1/2` Special Time cue!)* · `mood < 70%` → **`Side-Eye`**
  - `energy <= 20%` → **`Sigh`** · `tipsy >= 75%` → **`Blushy`** · `mood >= 92%` → **`Giggle`** · `tipsy <= 15%` → **`Smug`** · default **`Idle`**
  - Repeated **`NO`** answers anger her (draining `-4` energy below `30%`); apologizing with **`YES`** heals `+24` mood!
- **Traditional Slow Tamagotchi Pacing:** randomized auto-sleep **`5–7 min`** *(halves when energy `<= 10%`)*, calm idle chatter **`35–75 s`** *(won't cut off a line still being read!)*, stat ticks **`2.5–4.0 min`**, cozy typewriter (`44 ms/char` + `1.4 s` reading hold), deeper XP curve (`level × 300`), and **offline NTP clock catch-up** when powered back on after `> 5 min` away.
- **Exact *Drunken Goddess Reflux* Drink & Puke Rules:**
  - `< 20` shots mixes all `10` drink/cheers clips; `20+` uses the heavy wasted tier — both chain player POV (`Darling_Drink` / `Darling_Cheers`).
  - Exact puke milestones: **`5 → Puke #1`**, **`12 → Puke #2`**, **`19 → Puke #3`**, **`27 → Puke #4 + #5`**, **`50 → Soul Gone (#5)`** *(also triggers on `Russian Shot` `BANG!!`, `3-Cup` dud, `Hellspirytus`, and `Shot Blaster` loss)*.
  - Higher tipsy (`65–99%`) gently eases mood down toward **`70%` at `100%` tipsy** *(rare `1-in-12` dip to **`50%`**)*.
- **7 Games & Activities (`GAME` Menu — Giant `▲ UP` / `▼ DN` Buttons + Swipe):**
  - **`SHOT BLASTER (-20E)`:** tear-free `~30 FPS` space-shooter boss battle vs a swaying `40×40` Femme Soule — **1:1 finger drag-to-steer + auto-fire**! Tracks wins & fastest clear time.
  - **`3-CUP SHOTS (-18E)`** · **`COIN TOSS (-12E)`** · **`RUSSIAN SHOT (-15E)`** · **`PUKEY KISS (-10E)`**
  - **`SPECIAL TIME (-15E)`:** normally **`1-in-7`**, jumps to **`1-in-2` & ignores energy (`0%` OK!)** when `tipsy >= 90% & mood <= 76%`! Plays a **`14.5 s`** 5-panel sequence (`3×3.0 s` CGs + `2.2 s` `"THAT NIGHT"` intertitle + `3.3 s` Couch End), resetting **`tipsy = 0%`, `mood = 100%`, `energy = 100%`**. Refusals randomly nudge mood up or down.
  - **`BAR SHOP (COINS)`:** spend coins on **`Water Chaser`** (`10c`), **`Hellspirytus`** (`15c`), **`Demon Liver`** (`40c`, halves tipsy for `10` shots), and **`Usagi Plush`** (`55c`, extra restful sleep + unlocks **`Usagi Gift`** badge `16/16`!).
- **Touch-First UI & Hardware Features:** giant `68×32 px` `[SET]/[MENU]` tab on `HOME`, exact non-overlapping bounding boxes on every screen, chat-box-only dialogue hitbox (`y=206..244`), settled-tap swipe filtering, `4`-corner trimmed-mean calibration, **16 pixel-art badges** (tap any badge for its unlock hint!), **`STATS & INFO`** (`FB:PSRAM`, live `FPS`, `Uptime`, `IP`/`RSSI`), **`ANIM SPEED`** (`SLOW`/`NORM`/`FAST`), **`BRIGHTNESS`**, **`FLIP 180`**, 2-tap **`RESET SAVE`**, and **onboard/external WS2812 RGB rainbow loop** *(OFF by default!)*.
- **3 Ways to Connect Wi-Fi + Live Web Companion:**
  1. **Phone Hotspot (`SET → HOTSPOT WI-FI`):** join **`FemmeSoule-Setup`** → open **`http://192.168.4.1/setup`**.
  2. **On-Screen `WIFI SCAN` (`2.4 & 5 GHz`):** AP-safe scan + keyboard + automatic `30 s` reconnect.
  3. **USB Serial (`115200` baud):** `wifi SSID PASS`.  
  Once connected, open **`http://<board-IP>/`** or **`http://femmesoule.local/`** for the live synced dashboard (`FPS`, `PSRAM`, `Bar Shop`, `YES/NO`, `Special Time`, searchable `53`-clip gallery).

---

## Wiring Diagrams

> Any **2.8" `ILI9341` `240×320` SPI TFT** with **`XPT2046` resistive touch** works (brand doesn't matter). Leave `T_IRQ` disconnected. No resistors needed on the 4 optional buttons (internal `INPUT_PULLUP` to `GND`).

### Option 1: Waveshare `ESP32-C5-WIFI6-KIT` (`N32R8` — Default Code Pinout)

| Display / Touch Pin | ESP32-C5 Pin | Extra / Optional Pin | ESP32-C5 Pin |
| :--- | :--- | :--- | :--- |
| **`VCC`** | `3.3V` *(or `5V` if `J1` open)* | **`BTN_1`** *(SHOT / LEFT / YES)* | `GPIO 4` ↔ `GND` |
| **`GND`** | `GND` | **`BTN_2`** *(H2O / OK / FIRE)* | `GPIO 5` ↔ `GND` |
| **`RESET`** | `RST / EN` | **`BTN_3`** *(GAME / RIGHT / NO)* | `GPIO 9` ↔ `GND` |
| **`DC`** | `GPIO 24` | **`BTN_4`** *(NAP / hold=SET / BACK)* | `GPIO 10` ↔ `GND` |
| **`CS`** | `GPIO 23` | **`BOOT`** *(onboard!)* | `GPIO 28` *(short=SET/BACK, hold=AP)* |
| **`SCK` + `T_CLK`** | `GPIO 8` *(avoid `GPIO 6`!)* | **Onboard WS2812 RGB** | **`GPIO 27` (`RGB_BUILTIN`)** *(built-in!)* |
| **`MOSI (SDI)` + `T_DIN`** | `GPIO 7` | | |
| **`MISO (SDO)` + `T_DO`** | `GPIO 2` | **Do NOT use:** | `GPIO 15–22` (Flash/PSRAM), `GPIO 6` (`BAT_ADC` cap) |
| **`LED (BL)`** | `GPIO 25` | | |
| **`T_CS`** | `GPIO 1` | | |

```text
Waveshare ESP32-C5 (N32R8)            ILI9341 2.8" SPI TFT + XPT2046
--------------------------            ------------------------------
3.3V      --------------------------> VCC
GND       --------------------------> GND
RST / EN  --------------------------> RESET
GPIO 24   --------------------------> DC
GPIO 23   --------------------------> CS
GPIO 8    ---+----------------------> SCK   (not GPIO 6!)
             +----------------------> T_CLK
GPIO 7    ---+----------------------> SDI (MOSI)
             +----------------------> T_DIN
GPIO 2    ---+----------------------> SDO (MISO)
             +----------------------> T_DO
GPIO 25   --------------------------> LED (Backlight)
GPIO 1    --------------------------> T_CS
                                      T_IRQ (leave empty)
GPIO 27   [onboard WS2812 RGB LED]
GPIO 28   [onboard BOOT button]
GPIO 4,5,9,10 --- [optional tactile buttons] ---> GND
```

---

### Option 2: `ESP32-S3` (`N32R8` — `32 MB` Flash / `8 MB` Octal PSRAM)

> **Important `ESP32-S3 N32R8` (`WROOM-2`) note:** **`GPIO 26–37`** are reserved for internal Octal Flash & Octal PSRAM — **never connect wires to them**. Also note that on `WROOM-2` (`N32R8`) modules, **`GPIO 47/48`** can run on the `1.8 V` domain, so use a safe `3.3 V` GPIO (such as **`GPIO 18`**) for an external WS2812 NeoPixel!

| Display / Touch Pin | Recommended ESP32-S3 Pin | Extra / Optional Pin | Recommended ESP32-S3 Pin |
| :--- | :--- | :--- | :--- |
| **`VCC` / `GND` / `RESET`** | `3.3V` / `GND` / `RST (EN)` | **`BTN_1`** | `GPIO 4` ↔ `GND` |
| **`DC`** | `GPIO 9` | **`BTN_2`** | `GPIO 5` ↔ `GND` |
| **`CS`** | `GPIO 10` | **`BTN_3`** | `GPIO 6` ↔ `GND` |
| **`SCK` + `T_CLK`** | `GPIO 12` | **`BTN_4`** | `GPIO 7` ↔ `GND` |
| **`MOSI (SDI)` + `T_DIN`** | `GPIO 11` | **`BOOT`** *(onboard!)* | `GPIO 0` |
| **`MISO (SDO)` + `T_DO`** | `GPIO 13` | **WS2812 NeoPixel `DIN`** | **`GPIO 18`** *(external `3.3 V` safe pin)* — or **`GPIO 38`** *(DevKitC-1 v1.1 onboard)* |
| **`LED (BL)`** | `GPIO 14` | | |
| **`T_CS`** | `GPIO 21` | **Do NOT use:** | **`GPIO 26–37`** (Octal Flash/PSRAM) |

```text
External WS2812 NeoPixel (ESP32-S3 N32R8)
-----------------------------------------
5V (or 3.3V*) --------------------> VDD / 5V  (*5V preferred for full brightness)
GND           --------------------> GND       (share GND with ESP32-S3!)
GPIO 18       ---[ 330Ω resistor ]-> DIN      (recommended; protects first pixel!)
```
*(If powering a single NeoPixel from `5V` while driving `DIN` at `3.3 V`, most WS2812B LEDs work fine directly on short wires; add a `3.3 V → 5 V` level shifter if colors flicker, and keep brightness gentle.)*

**Matching `#define` lines to update at the top of `FemmeSoule_Tamagotchi_WiFi.ino` for `ESP32-S3`:**
```cpp
#define TFT_SCK     12
#define TFT_MOSI    11
#define TFT_MISO    13
#define TFT_CS      10
#define TFT_DC       9
#define TFT_RST     -1
#define TFT_BL      14
#define TOUCH_CS    21

#define BTN_1        4
#define BTN_2        5
#define BTN_3        6
#define BTN_4        7
#define BTN_BOOT     0

// Force external NeoPixel pin (overrides RGB_BUILTIN if using GPIO 18):
#define RGB_LED_PIN 18
#define LED_TARGET_PIN RGB_LED_PIN
```
*(Remove the `#ifdef RGB_BUILTIN ... #endif` block when overriding `LED_TARGET_PIN` for an external NeoPixel on `ESP32-S3`.)*

---

## How to Upload (Arduino IDE)

### 1. Board Package & Libraries
- **Additional Boards Manager URL** (**File → Preferences**):
  ```text
  https://espressif.github.io/arduino-esp32/package_esp32_index.json
  ```
- **Boards Manager:** install **`esp32`** by Espressif Systems (`3.3.x`+ recommended for `ESP32-C5` & `RGB_BUILTIN` fixes).
- **Library Manager:** install:
  - **`Adafruit GFX Library`**
  - **`Adafruit ILI9341`**
  - **`JPEGDEC`** *(by Larry Bank, `v1.8.2`+)*
  - **`XPT2046_Touchscreen`** *(by Paul Stoffregen)*

### 2. **Tools** Menu Settings

| Setting | ESP32-C5 (`N32R8`) | ESP32-S3 (`N32R8`) |
| :--- | :--- | :--- |
| **Board** | `ESP32C5 Dev Module` | `ESP32S3 Dev Module` |
| **USB CDC On Boot** | `"Disabled"` *(UART USB-C port)* | `"Enabled"` *(native USB)* or `"Disabled"` *(UART)* |
| **CPU Frequency** | `"240MHz (WiFi)"` | `"240MHz (WiFi)"` |
| **Flash Mode / Freq** | `"QIO"` / `"80MHz"` | `"OPI"` or `"QIO"` / `"80MHz"` |
| **Flash Size** | **`"32MB (256Mb)"`** *(NOT `4MB (32Mb)`!)* | **`"32MB (256Mb)"`** |
| **Partition Scheme** | **`"Custom"`** *(uses `partitions.csv`: `12 MB app0`!)* | **`"Custom"`** *(uses `partitions.csv`: `12 MB app0`!)* |
| **PSRAM** | **`"Enabled"`** | **`"OPI PSRAM"`** *(Octal PSRAM on N32R8!)* |
| **Upload Speed** | `"921600"` *(use `460800` if flaky)* | `"921600"` |

### 3. Flash & First Boot
1. Open **`FemmeSoule_Tamagotchi_WiFi.ino`** and verify **`secrets.h`**, **`animations_data.h`**, **`boot_intro.h`**, **`mini_font.h`**, and **`partitions.csv`** sit in the same folder.
2. Click **Upload (→)**. *(Stuck at `Connecting........`? Hold `BOOT`, tap `RST`, release `BOOT`.)*
3. On first boot, complete the **4-corner finger calibration** (live dot test + `SAVE & GO`).
4. Every subsequent power-on plays the **`240×320 @ 30 FPS` boot intro** → `HOME`!
5. Open **`SET → STATS & INFO`** to confirm **`FB:PSRAM`** and live `FPS`.

---

## Serial Monitor Commands (`115200` baud)

| Command | Action |
| :--- | :--- |
| `help` | List all available commands |
| `wifi SSID PASS` | Connect to Wi-Fi and save credentials in flash |
| `scan` / `ap` | Run `2.4 & 5 GHz` Wi-Fi scan / Start `FemmeSoule-Setup` hotspot |
| `intro` / `cal` | Replay boot intro / Re-run 4-corner touch calibration |
| `ledtest` | Cycle onboard/external WS2812 **Red → Green → Blue → Off** |
| `shot` / `water` / `kiss` / `ask` / `shop` / `stats` / `info` / `reset` | Trigger actions & inspect live telemetry |

---

## Quick Troubleshooting

- **Onboard LED on `ESP32-C5-WIFI6-KIT`:** the red/green **power & charge LEDs** are hardwired to the `ETA6098` charger / `3.3 V` rail and cannot be turned off in software — only the separate **WS2812 RGB LED (`GPIO 27`)** is controlled by **`SET → RGB LED`**. Run **`ledtest`** in Serial Monitor to test it; if swapped red/green, set `#define RGB_LED_SWAP_RG 1`.
- **Sketch too big:** confirm **`Flash Size = 32MB (256Mb)`** and **`Partition Scheme = Custom`** (`partitions.csv` gives `12 MB app0`; total build is `~7.5 MB`).
- **Low FPS / tearing:** verify **`PSRAM = Enabled`** (`OPI PSRAM` on S3) and check `FB:PSRAM` in **`SET → STATS & INFO`**.
- **Noisy display lines:** lower `#define SPI_HZ 40000000` to `27000000` on longer jumper wires.
- **Wrong touch spot after flipping `180°`:** hold **`BOOT`** during power-on (or type `cal` in Serial) to recalibrate.

---

## License

Code and documentation are released under the **MIT License** — see [LICENSE](LICENSE).

> **Third-party media exclusion:** The MIT License covers the firmware code and documentation only. It does **not** grant rights to *Drunken Goddess Reflux*, **Femme Soule**, the Digital Artbook sprites, logo, illustrations, shop item icons, achievement badges, boot intro video, or banner imagery. All character, artwork, and game rights belong to their original creator(s). Use assets from your own legally purchased copy of the game/artbook.

---

## Creator & Tools

- **Sole Creator:** [@Pokemonarmy360](https://github.com/Pokemonarmy360) — Concept, design, hardware build, gameplay rules, testing, and direction.
- **Co-Helper & Coding Agent:**
  - **Google Antigravity** *(Paid)* ([Google on GitHub](https://github.com/google)) — Agentic coding assistant & co-helper

---

## 💖 Support / Contact

Want to test builds, share feedback, or support this project? Connect directly:

[![GitHub](https://img.shields.io/badge/GitHub-Pokemonarmy360-%23121011.svg?style=flat&logo=github&logoColor=white)](https://github.com/Pokemonarmy360) [![Instagram](https://img.shields.io/badge/Instagram-Pokemonarmy360-%23E4405F.svg?style=flat&logo=instagram&logoColor=white)](https://www.instagram.com/pokemonarmy360/) [![Discord](https://img.shields.io/badge/Discord-Pokemonarmy360%20Server-%235865F2.svg?style=flat&logo=discord&logoColor=white)](https://discord.gg/gxNmbHDCXB)

- 🐙 **GitHub:** [@Pokemonarmy360](https://github.com/Pokemonarmy360)
- 📸 **Instagram:** [Pokemonarmy360](https://www.instagram.com/pokemonarmy360/)
- 💬 **Discord Server:** [Pokemonarmy360](https://discord.gg/gxNmbHDCXB)
