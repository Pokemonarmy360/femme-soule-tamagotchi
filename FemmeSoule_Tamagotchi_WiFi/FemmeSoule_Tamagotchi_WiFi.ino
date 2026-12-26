/*
 * Femme Soule Tamagotchi Wi-Fi — Pandemonium Deluxe Edition
 * (Drunken Goddess Reflux Portrait 240x320 Handheld)
 *
 * Display + Touch (ESP32-C5-WIFI6-KIT N32R8 + 2.8" ILI9341 + XPT2046):
 *   TFT_SCK=8 (NOT 6!), MOSI=7, MISO=2, CS=23, DC=24, RST=EN(-1), BL=25, TOUCH_CS=1
 *   Onboard WS2812 RGB LED = GPIO 27 (toggleable in Settings -> RGB LED)
 *
 * Optional 4 Physical Tactile Buttons (wire each between GPIO and GND — no resistors!):
 *   BTN_1 = GPIO 4   -> SHOT (Home)   | LEFT / PREV / CUP 1 / HEADS / YES
 *   BTN_2 = GPIO 5   -> H2O (Home)    | OK / FIRE / CUP 2
 *   BTN_3 = GPIO 9   -> GAME (Home)   | RIGHT / NEXT / CUP 3 / TAILS / NO
 *   BTN_4 = GPIO 10  -> NAP/HOLD=CFG  | BACK / EXIT
 *   BOOT  = GPIO 28  -> (onboard!) Short=Settings/Back, Hold=Hotspot Wi-Fi AP, Boot-hold=Calibrate
 *
 * Works 100% by touch without soldering buttons, OR 100% by buttons even without touch!
 *
 * Arduino IDE Tools Settings (ESP32-C5 N32R8):
 *   Board:            ESP32C5 Dev Module
 *   USB CDC On Boot:  Disabled (UART USB-C port)
 *   CPU Frequency:    240MHz (WiFi)
 *   Flash Size:       16MB (128Mb) or 32MB (256Mb) — NOT 4MB (32Mb)!
 *   Partition Scheme: Custom  (uses partitions.csv in this folder: 12 MB app0!)
 *   PSRAM:            Enabled
 *   Upload Speed:     921600
 *
 * Wi-Fi (3 easy ways — works even without touchscreen typing!):
 *   1. Settings -> HOTSPOT WI-FI -> join "FemmeSoule-Setup" -> http://192.168.4.1/setup
 *   2. Settings -> WIFI SCAN (2.4 & 5 GHz scan + on-screen keyboard)
 *   3. USB Serial (115200): wifi YourSSID YourPass  (or: help, scan, ap, cal, shot, kiss, shop)
 */

#include <SPI.h>
#include <WiFi.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <Preferences.h>
#include <time.h>

#include <Adafruit_GFX.h>
#include <Adafruit_ILI9341.h>
#include <JPEGDEC.h>
#include <XPT2046_Touchscreen.h>

#include "secrets.h"
#include "mini_font.h"
#include "animations_data.h"
#include "boot_intro.h"

// ===================== PIN CONFIG ============================
#define TFT_SCK         8
#define TFT_MOSI        7
#define TFT_MISO        2
#define TFT_CS         23
#define TFT_DC         24
#define TFT_RST        -1
#define TFT_BL         25
#define TOUCH_CS        1
#define RGB_LED_PIN    27
#define RGB_LED_SWAP_RG 0  // Set to 1 if your board swaps red/green on the onboard RGB LED
#ifdef RGB_BUILTIN
  #define LED_TARGET_PIN RGB_BUILTIN
#else
  #define LED_TARGET_PIN RGB_LED_PIN
#endif

// Optional 4 physical buttons (active LOW, internal INPUT_PULLUP)
#define BTN_1           4  // SHOT / LEFT / PREV / CUP 1
#define BTN_2           5  // H2O  / OK   / SELECT / CUP 2
#define BTN_3           9  // GAME / RIGHT/ NEXT / CUP 3
#define BTN_4          10  // NAP  / BACK / long=SETTINGS
#define BTN_BOOT       28  // Onboard Waveshare ESP32-C5 BOOT button

#define SPI_HZ   40000000  // Drop to 27000000 if long jumper wires show static
#define CAL_VER         4  // 4-corner trimmed-mean calibration version

// ===================== LAYOUT (240x320 PORTRAIT) =============
#define SCR_W         240
#define SCR_H         320
#define TOP_H          18
#define STAGE_Y        18  // 240x188 Hell-Bar stage (y=18..206)
#define BOX_Y         206  // Game Boy / RPG speech box (h=38, y=206..244)
#define BOX_H          38
#define METER_Y       244  // 3 compact neon stat bars (h=32, y=244..276)
#define BTN_Y         278  // 4 big touch buttons (h=38, y=278..316)

// ===================== TIMINGS & TUNING ======================
#define IDLE_EVENT_MIN_MS  35000UL   // Calm Tamagotchi idle chatter (35-75s randomized)
#define IDLE_EVENT_MAX_MS  75000UL
#define AUTO_SLEEP_MIN_MS 300000UL   // Randomized auto-sleep: 5-7 min (50-70% of 10 min)
#define AUTO_SLEEP_MAX_MS 420000UL
#define DECAY_MIN_MS      150000UL   // Randomized stat tick: 2.5-4.0 min
#define DECAY_MAX_MS      240000UL
#define TYPE_CHAR_MS          44UL   // Cozy Game Boy text pace (~1.2-1.5s per line)
#define DLG_READ_HOLD_MS    1400UL   // Minimum linger after typing ends before idle events
#define TOUCH_Z_MIN         360
#define TOUCH_CAL_Z_MIN     380
#define WIFI_RETRY_MS     30000UL
#define SAVE_INTERVAL_MS  60000UL

// ===================== THEME COLORS (RGB565) =================
#define C_BG      0x0821
#define C_PANEL   0x1843
#define C_BOX     0x0842
#define C_BORDER  0xA9F4
#define C_HI      0xFCD9
#define C_TEXT    0xFFDF
#define C_MUTED   0xC598
#define C_PINK    0xF2D4
#define C_AMBER   0xFCA4
#define C_RED     0xF8E7
#define C_CYAN    0x467F
#define C_GREEN   0x4F2D
#define C_GOLD    0xFE86
#define C_BTN     0x28A6
#define C_BTN_HI  0x616D

// Byte-swap native RGB565 -> big-endian wire order for stageFb
static inline uint16_t be16(uint16_t c) { return (uint16_t)((c >> 8) | (c << 8)); }

// ===================== BUTTON LABELS =========================
struct BtnRect { int16_t x, y, w, h; const char* label; uint16_t accent; };
static const BtnRect HOME_BTNS[4] = {
  {   4, BTN_Y, 55, 38, "SHOT", C_AMBER },
  {  63, BTN_Y, 55, 38, "H2O",  C_CYAN  },
  { 122, BTN_Y, 55, 38, "GAME", C_PINK  },
  { 181, BTN_Y, 55, 38, "NAP",  C_MUTED },
};

// ===================== SCREENS ===============================
enum AppScreen : uint8_t {
  SCR_HOME = 0,
  SCR_SETTINGS = 1,
  SCR_ACH = 2,
  SCR_GAME_MENU = 3,
  SCR_CUPS = 4,
  SCR_COIN = 5,
  SCR_ASK = 6,
  SCR_WIFI_LIST = 7,
  SCR_WIFI_KB = 8,
  SCR_AP_INFO = 9,
  SCR_SHOOTER = 10,
  SCR_SPECIAL_ASK = 11,
  SCR_SHOP = 12,
  SCR_STATS = 13,
};

enum CupsPhase : uint8_t { CUPS_SHUFFLE = 0, CUPS_PICK = 1, CUPS_REVEAL = 2 };
enum CoinPhase : uint8_t { COIN_TOSSING = 0, COIN_PICK = 1 };

// ===================== AUTHENTIC LORE DATA ===================
static const char* const LEVEL_TITLES[] = {
  "New Soul", "Barfly", "Regular", "Tipsy Guest", "Drink Demon",
  "Shot Queen", "High Roller", "Bride of Hell", "Pandemonium", "Reflux God"
};

static const char* const PAT_QUOTES[] = {
  "I've been waiting for you so long.",
  "Together forever in Hell, okay?",
  "I won't let you go home, Darling.",
  "You hate reality too, don't you?",
  "Our fates are sealed here together.",
  "What if I apply to be your wife?",
  "Femme Femme Femme Femme... heh~",
  "Closer every drink, my Darling~",
};
static const char* const LOW_MOOD_QUOTES[] = {
  "No one believes in me anymore...",
  "Don't listen to voices calling me.",
  "I'm afraid they're curses on me...",
  "Too sober to deal with reality.",
  "Heh... careful, or I'll say Burn.",
};
static const char* const DRINK_LOW_QUOTES[] = {
  "One drink, one chat, Darling~",
  "Angel's Share? No, Demon's Share!",
  "Another pour from Pandemonium.",
  "Check the glass, land creature~",
  "Don't hit the dud bottle now!",
  "Smells like sin and cherries~",
};
static const char* const DRINK_HIGH_QUOTES[] = {
  "You got me drunk! Take credit!",
  "Body can't settle for normal now?",
  "Astaquila hits like Astaroth...",
  "Hellspirytus ABV 9! NO BRAKES!",
  "I love you! I adore you! More!",
  "Let's drink all of Hell dry!!",
};
static const char* const WATER_QUOTES[] = {
  "Water chaser! ABV -3... saved!",
  "Smart move keeping a candle lit.",
  "Sobers me up... boring but safe.",
  "Good catch before Armageddon~",
};
static const char* const IDLE_QUOTES[] = {
  "Drink in Hell, forget the world.",
  "3 glasses, new demonic rule!",
  "Spend coins at the Bar Shop~",
  "Got a Goddess Fragment hidden?",
  "Breakthrough smashes the dud!",
  "Heaven or Hell? Flip the coin.",
  "Care for a round of Asmoretto?",
};
static const char* const BORED_QUOTES[] = {
  "Nothing written on it... a dud!",
  "Waiting at the stool forever...",
  "My back room has secrets, y'know.",
  "Entertain a fallen goddess, hm?",
};
static const char* const ASK_QUESTIONS[] = {
  "Marry me in Pandemonium?",
  "Stay in Hell with me forever?",
  "Take responsibility for my drinks?",
  "Drink Hellspirytus with me?",
  "Am I still your Goddess, Darling?",
  "Close the door to reality?",
  "Let's drink Hell completely dry?",
  "Trade your soul for one shot?",
};
static const char* const NO_QUOTES[] = {
  "...NO? Burn.",
  "You can't leave Pandemonium.",
  "Fine. Drink the dud then.",
  "Breaking my heart, Darling...",
};
static const char* const SPECIAL_NO_UP_QUOTES[] = {
  "Not tonight, Darling~",
  "Heh... bold of you to ask!",
  "Maybe after one more drink~",
};
static const char* const SPECIAL_NO_DOWN_QUOTES[] = {
  "No, I do not want to.",
  "Buy me 10 Hellspirytus first!",
  "Dream on, land based creature!",
};

static const char* const BADGE_HINTS[BADGE_COUNT] = {
  "Pour your 1st shot!",
  "Reach 5 total shots (Puke #1).",
  "Reach 12 total shots (Puke #2).",
  "Reach 19 total shots (Puke #3).",
  "Reach 27 total shots (Puke #4).",
  "Reach 50 total shots (Soul Gone).",
  "Play Pukey Kiss in GAME menu.",
  "Answer YES in a chat prompt!",
  "Survive Russian Shot roulette.",
  "Hold 100+ coins at once!",
  "Reach Level 5 (Drink Demon).",
  "Reach Level 10 (Reflux God).",
  "Beat the Shot Blaster boss!",
  "Answer 5 YES/NO chat prompts.",
  "Trigger rare 1/7 Special Time!",
  "Gift the Usagi Plush in Shop!",
};

struct ShopItemMeta { const char* name; const char* shortName; const char* desc; uint16_t price; uint16_t accent; };
static const ShopItemMeta SHOP_ITEMS[4] = {
  { "Water Chaser", "Water",      "-45T +40E",  10, C_CYAN },
  { "Hellspirytus", "Hellspirit", "+25M 2xXP",  15, C_PINK },
  { "Demon Liver",  "DemonLiver", "10x 1/2T",   40, C_GOLD },
  { "Usagi Plush",  "UsagiPlush", "Gift+Badge", 55, C_HI   },
};

// Non-repeating quote pickers
uint8_t lastPatQ = 255, lastLowQ = 255, lastDLQ = 255, lastDHQ = 255;
uint8_t lastWQ = 255, lastIQ = 255, lastBQ = 255, lastAskQ = 255, lastNoQ = 255, lastSpecQ = 255;
const char* pickNonRepeat(const char* const* arr, uint8_t n, uint8_t &last) {
  if (n <= 1) return arr[0];
  uint8_t idx = (uint8_t)(esp_random() % n);
  if (idx == last) idx = (uint8_t)((idx + 1 + (esp_random() % (n - 1))) % n);
  last = idx;
  return arr[idx];
}

// ===================== GLOBALS ===============================
Adafruit_ILI9341 tft(TFT_CS, TFT_DC, TFT_RST);
XPT2046_Touchscreen ts(TOUCH_CS);
JPEGDEC jpeg;
WebServer server(80);
Preferences prefs;

// PSRAM full-stage framebuffer (240x188x2 = 90,240 bytes, big-endian RGB565)
uint16_t* stageFb = nullptr;
bool fbActive = false;

// Small cached badge bitmap for zero-flicker toast compositing onto stageFb
uint16_t toastIcon[40 * 40];
bool toastIconReady = false;
int8_t toastBadge = -1;
uint32_t toastUntilMs = 0;

// FPS measurement
uint32_t fpsFrameCount = 0;
uint32_t fpsWindowMs = 0;
float currentFps = 0.0f;

struct TouchCal {
  int16_t xMin = 240, xMax = 3850;
  int16_t yMin = 240, yMax = 3850;
  uint8_t swapXY = 0;
  uint8_t flipX = 0;
  uint8_t flipY = 0;
  uint8_t ver = 0;
  uint8_t tftRot = 0;
  uint8_t bright = 100;   // 25 / 50 / 75 / 100 %
  uint8_t animSpd = 1;    // 0=SLOW (1.30x), 1=NORM (1.00x), 2=FAST (0.75x)
  uint8_t ledOn = 0;      // Onboard GPIO 27 RGB mood LED (OFF by default)
} tcal;

struct PetState {
  int16_t  mood = 76;
  int16_t  tipsy = 12;
  int16_t  energy = 90;
  uint32_t xp = 0;
  uint16_t level = 1;
  uint32_t pets = 0;
  uint32_t drinks = 0;
  uint32_t pukes = 0;
  uint32_t coins = 25;
  uint16_t chats = 0;
  uint16_t achMask = 0;
  uint8_t  liverCharges = 0; // Demon Liver buff (halves tipsy gain per shot)
  uint8_t  ownedUsagi = 0;   // Permanent plushie gift
  uint16_t shWins = 0;       // Shot Blaster wins
  uint32_t shBestMs = 0;     // Fastest Shot Blaster clear (ms)
  bool     sleeping = false;
} pet;

struct AnimPlayer {
  uint8_t  clipId = CLIP_IDLE;
  uint8_t  chain1 = 255;
  uint8_t  chain2 = 255;
  uint16_t stepIdx = 0;
  int8_t   dir = 1;
  bool     oncePP = false;
  uint32_t lastFrameMs = 0;
  uint32_t clipSeq = 0;
  uint16_t frameGlobal = 0;
  uint16_t lastDrawnGlobal = 65535;
} anim;

// Zero-flicker incremental typewriter state
char     dlgFull[88] = "Welcome back to Pandemonium, Darling!";
char     dlgLine1[37] = "";
char     dlgLine2[37] = "";
uint8_t  dlgLen1 = 0, dlgLen2 = 0, dlgTotalVis = 0;
uint8_t  dlgShown = 0;
uint32_t dlgLastMs = 0;
uint32_t dlgHoldUntilMs = 0;
bool     dlgDirty = true;
bool     caretOn = false;
uint32_t caretMs = 0;

// UI / App state
AppScreen screen = SCR_HOME;
bool wifiConnected = false;
bool apActive = false;
bool webStarted = false;
bool stageBlocked = false;
bool hudDirty = true;
bool stateDirty = false;
bool pendingWifiJoin = false;
String pendingSsid = "";
String pendingPass = "";
bool resetConfirmArmed = false;
uint32_t resetConfirmUntilMs = 0;
int8_t flashBtnIdx = -1;
uint32_t flashBtnUntilMs = 0;

// Top-bar cache (avoids redundant redraw flicker!)
uint16_t lastTopLv = 65535;
uint32_t lastTopDr = 0xFFFFFFFFUL, lastTopCo = 0xFFFFFFFFUL, lastTopPk = 0xFFFFFFFFUL;
uint8_t  lastTopNet = 255, lastTopBuff = 255, lastTopHome = 255;
char     lastTopTime[8] = "";

// Meter cache (avoids redundant redraw flicker!)
int16_t lastBarMood = -1, lastBarTipsy = -1, lastBarEnergy = -1;

// Menus & scroll state
uint8_t  menuCursor = 0;
uint8_t  gameScroll = 0;
uint8_t  setScroll = 0;
uint8_t  achPage = 0;
uint8_t  patIdx = 0;
uint8_t  stillIdx = 0;
bool     swipeActive = false;
int16_t  swipeStartX = 0, swipeStartY = 0, swipeLastX = 0, swipeLastY = 0;
int32_t  tapSumX = 0, tapSumY = 0;
uint16_t tapCount = 0;
uint8_t  swipeMisses = 0;
uint32_t lastInteractMs = 0;
uint32_t nextIdleEventMs = 45000UL;
uint32_t nextAutoSleepMs = 360000UL;
uint32_t nextDecayMs = 180000UL;
uint32_t savedEpoch = 0;
bool     offlineCatchupDone = false;
uint32_t lastSaveMs = 0;
uint32_t lastTouchMs = 0;
uint32_t lastWifiCheckMs = 0;
uint32_t lastClockCheckMs = 0;
uint32_t lastLedMs = 0;
uint32_t ledRainbowUntilMs = 0;
uint8_t  lastLedR = 255, lastLedG = 255, lastLedB = 255;

// Shot Blaster (tear-free stageFb Space Shooter!)
struct ShProj { int16_t x, y; bool active; };
struct ShSpark { int16_t x, y; int8_t vx, vy; uint8_t life; uint16_t col; };
int16_t  shPx = 120;
int16_t  shBossX = 100;
int8_t   shBossDir = 2;
int8_t   shBossHp = 14, shLives = 3;
uint8_t  shBossFlash = 0, shHitFlash = 0;
int8_t   shTouchDir = 0;
bool     shTouchFire = false;
uint32_t shTickMs = 0, shBossShotMs = 0, shFireCdMs = 0, shStartMs = 0;
ShProj   shBullets[6];
ShProj   shDrops[7];
ShSpark  shSparks[14];

// Mini-games
CupsPhase cupsPhase = CUPS_SHUFFLE;
uint8_t   safeCup = 0;
uint8_t   pickedCup = 0;
uint32_t  mgTimerMs = 0;
CoinPhase coinPhase = COIN_TOSSING;
uint8_t   coinResult = 0;

// Wi-Fi Scanner & Keyboard
struct WifiNet { char ssid[33]; int32_t rssi; bool open; };
static const uint8_t MAX_WIFI_NETS = 16;
static const uint8_t WIFI_PER_PAGE = 4;
WifiNet  wifiNets[MAX_WIFI_NETS];
uint8_t  wifiNetCount = 0;
uint8_t  wifiPage = 0;
String   savedSsid = "";
String   savedPass = "";
char     kbSsid[33] = "";
char     kbPass[65] = "";
uint8_t  kbMode = 0;
bool     kbShow = false;

// Button debounce / hold tracking
struct BtnState { uint8_t pin; bool last; uint32_t downMs; bool longFired; };
BtnState physBtns[5] = {
  { BTN_1, HIGH, 0, false },
  { BTN_2, HIGH, 0, false },
  { BTN_3, HIGH, 0, false },
  { BTN_4, HIGH, 0, false },
  { BTN_BOOT, HIGH, 0, false },
};

String serialBuf = "";

// Explicit forward declarations (avoids Arduino IDE ctags skipping functions after raw HTML strings)
void buyShopItem(uint8_t idx, bool stayInShop);
bool connectToNetwork(const String& ssid, const String& pass, bool saveOnSuccess);
int doWifiScanSync();
void drawAchievements();
void drawCoinChoice();
void drawDialogFrame();
void drawKbPasswordField();
void drawShopMenu();
void drawStaticChrome();
void drawStatsScreen();
void drawTopBar(bool force);
void drawWifiKeyboard(const char* err);
void drawWifiList();
void handlePhysButton(uint8_t idx, bool isLong);
void handleSerialLine(String line);
void handleTouch(int16_t sx, int16_t sy, uint32_t now);
void joinSelectedOpenWifi(const char* ssid);
void openAskDialog();
void openGameMenu();
void openShopMenu();
void openSpecialTimePrompt();
void playBootIntro();
void pollButtons(uint32_t now);
bool readScreenTouch(int16_t &sx, int16_t &sy);
void saveState();
void scanWifiWithLoading();
void setDialog(const char* txt);
void setupWebServer();
void startCoinGame();
void startCupsGame();
void startRussianShotGame();
void startSetupHotspot();
void startShotBlaster();
void stopSetupHotspot();
void tickDialog(uint32_t now);

// ===================== HELPER: JSON ESCAPE ===================
String jsonEscape(const char* s) {
  String out;
  out.reserve(strlen(s) + 8);
  for (; *s; s++) {
    unsigned char c = (unsigned char)*s;
    if (c == '"')       out += "\\\"";
    else if (c == '\\') out += "\\\\";
    else if (c == '\b') out += "\\b";
    else if (c == '\f') out += "\\f";
    else if (c == '\n') out += "\\n";
    else if (c == '\r') out += "\\r";
    else if (c == '\t') out += "\\t";
    else if (c >= 0x20) out += (char)c;
  }
  return out;
}

// ===================== RGB LED MOOD SYNC (RGB_BUILTIN / GPIO 27) ===========
void writeRgbForce(uint8_t r, uint8_t g, uint8_t b) {
  lastLedR = r; lastLedG = g; lastLedB = b;
#if RGB_LED_SWAP_RG
  rgbLedWrite(LED_TARGET_PIN, g, r, b);
#else
  rgbLedWrite(LED_TARGET_PIN, r, g, b);
#endif
}

void writeRgbRaw(uint8_t r, uint8_t g, uint8_t b) {
  if (r == lastLedR && g == lastLedG && b == lastLedB) return;
  writeRgbForce(r, g, b);
}

void triggerLedCelebration(uint32_t durMs) {
  ledRainbowUntilMs = millis() + durMs;
}

void tickMoodLed(uint32_t now) {
  if (now - lastLedMs < 40) return;
  lastLedMs = now;
  if (!tcal.ledOn) { writeRgbRaw(0, 0, 0); return; }

  // Continuous smooth rainbow loop across all colors whenever RGB LED is ON
  // (3x faster during celebrations like level-up, badges, or Special Time!)
  uint8_t p = (uint8_t)(((now < ledRainbowUntilMs) ? (now / 10) : (now / 28)) & 0xFF);
  uint8_t r = 0, g = 0, b = 0;
  if (p < 85) {
    uint8_t v = (uint8_t)((uint16_t)p * 75 / 85);
    r = (uint8_t)(75 - v); g = v; b = 0;
  } else if (p < 170) {
    uint8_t v = (uint8_t)((uint16_t)(p - 85) * 75 / 85);
    r = 0; g = (uint8_t)(75 - v); b = v;
  } else {
    uint8_t v = (uint8_t)((uint16_t)(p - 170) * 75 / 85);
    r = v; g = 0; b = (uint8_t)(75 - v);
  }
  writeRgbRaw(r, g, b);
}

// ===================== FRAMEBUFFER PRIMITIVES ================
void selectTft() {
  digitalWrite(TOUCH_CS, HIGH);
  delayMicroseconds(10);
}

void initFramebuffer() {
#if defined(BOARD_HAS_PSRAM) || defined(CONFIG_SPIRAM)
  stageFb = (uint16_t*)ps_malloc((size_t)STAGE_W * (size_t)STAGE_H * sizeof(uint16_t));
#else
  stageFb = nullptr;
#endif
  if (!stageFb) {
    // Only fall back to internal heap if enough contiguous RAM remains
    if (ESP.getMaxAllocHeap() > (STAGE_W * STAGE_H * 2 + 65536)) {
      stageFb = (uint16_t*)malloc((size_t)STAGE_W * (size_t)STAGE_H * sizeof(uint16_t));
    }
  }
  fbActive = (stageFb != nullptr);
  Serial.printf("Stage framebuffer: %s (%u B, free PSRAM=%lu B)\n",
                fbActive ? "PSRAM/HEAP SINGLE-BLIT" : "DIRECT-SPI FALLBACK",
                (unsigned)(STAGE_W * STAGE_H * 2),
                (unsigned long)ESP.getFreePsram());
}

void fbClear(uint16_t colNative) {
  if (!fbActive) return;
  uint16_t b = be16(colNative);
  uint32_t pair = ((uint32_t)b << 16) | b;
  uint32_t* p32 = (uint32_t*)stageFb;
  uint32_t cnt32 = ((uint32_t)STAGE_W * (uint32_t)STAGE_H) >> 1;
  while (cnt32--) *p32++ = pair;
}

static inline void fbPixel(int16_t x, int16_t y, uint16_t colBE) {
  if ((uint16_t)x < STAGE_W && (uint16_t)y < STAGE_H) {
    stageFb[y * STAGE_W + x] = colBE;
  }
}

void fbFillRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t colNative) {
  if (!fbActive || w <= 0 || h <= 0) return;
  int16_t x0 = max((int16_t)0, x), y0 = max((int16_t)0, y);
  int16_t x1 = min((int16_t)STAGE_W, (int16_t)(x + w));
  int16_t y1 = min((int16_t)STAGE_H, (int16_t)(y + h));
  uint16_t b = be16(colNative);
  for (int16_t yy = y0; yy < y1; yy++) {
    uint16_t* row = stageFb + yy * STAGE_W;
    for (int16_t xx = x0; xx < x1; xx++) row[xx] = b;
  }
}

void fbDrawRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t colNative) {
  if (!fbActive || w <= 0 || h <= 0) return;
  fbFillRect(x, y, w, 1, colNative);
  fbFillRect(x, y + h - 1, w, 1, colNative);
  fbFillRect(x, y, 1, h, colNative);
  fbFillRect(x + w - 1, y, 1, h, colNative);
}

void fbDrawTriangleFilled(int16_t x0, int16_t y0, int16_t x1, int16_t y1, int16_t x2, int16_t y2, uint16_t colNative) {
  if (!fbActive) return;
  // Simple scanline fill for small shooter ship triangles
  if (y0 > y1) { int16_t t = y0; y0 = y1; y1 = t; t = x0; x0 = x1; x1 = t; }
  if (y1 > y2) { int16_t t = y1; y1 = y2; y2 = t; t = x1; x1 = x2; x2 = t; }
  if (y0 > y1) { int16_t t = y0; y0 = y1; y1 = t; t = x0; x0 = x1; x1 = t; }
  int16_t totalH = y2 - y0;
  if (totalH <= 0) return;
  uint16_t b = be16(colNative);
  for (int16_t y = y0; y <= y2; y++) {
    if ((uint16_t)y >= STAGE_H) continue;
    bool secondHalf = (y > y1) || (y1 == y0);
    int16_t segH = secondHalf ? (y2 - y1) : (y1 - y0);
    if (segH == 0) segH = 1;
    int32_t ax = x0 + (int32_t)(x2 - x0) * (y - y0) / totalH;
    int32_t bx = secondHalf
      ? (x1 + (int32_t)(x2 - x1) * (y - y1) / segH)
      : (x0 + (int32_t)(x1 - x0) * (y - y0) / segH);
    if (ax > bx) { int32_t t = ax; ax = bx; bx = t; }
    int16_t lx = max((int16_t)0, (int16_t)ax);
    int16_t rx = min((int16_t)(STAGE_W - 1), (int16_t)bx);
    uint16_t* row = stageFb + y * STAGE_W;
    for (int16_t x = lx; x <= rx; x++) row[x] = b;
  }
}

void fbDrawText(int16_t x, int16_t y, const char* s, uint16_t colNative) {
  if (!fbActive || !s) return;
  uint16_t b = be16(colNative);
  for (; *s; s++, x += 6) {
    unsigned char ch = (unsigned char)*s;
    if (ch < 32 || ch > 126) ch = '?';
    const uint8_t* g = MINI_FONT5X7[ch - 32];
    for (uint8_t cx = 0; cx < 5; cx++) {
      uint8_t colBits = pgm_read_byte(&g[cx]);
      for (uint8_t cy = 0; cy < 7; cy++) {
        if (colBits & (1U << cy)) fbPixel(x + cx, y + cy, b);
      }
    }
  }
}

void flushStageFb() {
  if (!fbActive) return;
  selectTft();
  tft.startWrite();
  tft.setAddrWindow(0, STAGE_Y, STAGE_W, STAGE_H);
  tft.writePixels(stageFb, (uint32_t)STAGE_W * (uint32_t)STAGE_H, true, true);
  tft.endWrite();

  fpsFrameCount++;
  uint32_t now = millis();
  if (now - fpsWindowMs >= 1000UL) {
    currentFps = (float)fpsFrameCount * 1000.0f / (float)(now - fpsWindowMs);
    fpsFrameCount = 0;
    fpsWindowMs = now;
  }
}

// ===================== JPEG RENDERERS ========================
int JPEGDrawDirect(JPEGDRAW *pDraw) {
  if (pDraw->x >= SCR_W || pDraw->y >= SCR_H) return 1;
  int w = pDraw->iWidth, h = pDraw->iHeight;
  if (pDraw->x + w > SCR_W) w = SCR_W - pDraw->x;
  if (pDraw->y + h > SCR_H) h = SCR_H - pDraw->y;
  tft.setAddrWindow(pDraw->x, pDraw->y, w, h);
  tft.writePixels(pDraw->pPixels, (uint32_t)w * (uint32_t)h);
  return 1;
}

int JPEGDrawStageFb(JPEGDRAW *pDraw) {
  int dx = pDraw->x, dy = pDraw->y;
  int w = pDraw->iWidth, h = pDraw->iHeight;
  if (dx >= STAGE_W || dy >= STAGE_H) return 1;
  if (dx + w > STAGE_W) w = STAGE_W - dx;
  if (dy + h > STAGE_H) h = STAGE_H - dy;
  if (w <= 0 || h <= 0) return 1;
  const uint16_t* src = pDraw->pPixels;
  for (int row = 0; row < h; row++) {
    memcpy(stageFb + (dy + row) * STAGE_W + dx, src + row * pDraw->iWidth, (size_t)w * 2);
  }
  return 1;
}

int JPEGDrawToastIcon(JPEGDRAW *pDraw) {
  int dx = pDraw->x, dy = pDraw->y;
  int w = pDraw->iWidth, h = pDraw->iHeight;
  if (dx >= 40 || dy >= 40) return 1;
  if (dx + w > 40) w = 40 - dx;
  if (dy + h > 40) h = 40 - dy;
  const uint16_t* src = pDraw->pPixels;
  for (int row = 0; row < h; row++) {
    memcpy(toastIcon + (dy + row) * 40 + dx, src + row * pDraw->iWidth, (size_t)w * 2);
  }
  return 1;
}

void compositeToastIntoFb(uint32_t now) {
  if (!fbActive || toastBadge < 0) return;
  if (now >= toastUntilMs) { toastBadge = -1; return; }
  // Clean floating gold badge pill in top-left of stage (zero flicker!)
  fbFillRect(4, 4, 154, 46, C_BOX);
  fbDrawRect(4, 4, 154, 46, C_GOLD);
  fbDrawRect(5, 5, 152, 44, 0x72A0);
  if (toastIconReady) {
    for (int16_t iy = 0; iy < 40; iy++) {
      memcpy(stageFb + (7 + iy) * STAGE_W + 7, toastIcon + iy * 40, 40 * 2);
    }
  }
  fbDrawText(52, 13, "ACHIEVEMENT!", C_GOLD);
  fbDrawText(52, 28, BADGE_NAMES[toastBadge], C_TEXT);
}

void compositeHomeSetTabIntoFb() {
  if (!fbActive || screen != SCR_HOME) return;
  // Lower half of giant 68x32 Settings tab (top half drawn in drawTopBar at y=0..17)
  fbFillRect(172, 0, 68, 14, C_BTN_HI);
  fbFillRect(172, 0, 1, 14, C_HI);
  fbFillRect(239, 0, 1, 14, C_HI);
  fbFillRect(172, 13, 68, 1, C_HI);
  fbDrawText(191, 3, "MENU", C_HI);
}

void drawHomeSetTabDirect() {
  if (fbActive || screen != SCR_HOME) return;
  selectTft();
  tft.fillRect(172, STAGE_Y, 68, 14, C_BTN_HI);
  tft.drawFastVLine(172, STAGE_Y, 14, C_HI);
  tft.drawFastVLine(239, STAGE_Y, 14, C_HI);
  tft.drawFastHLine(172, STAGE_Y + 13, 68, C_HI);
  tft.setTextSize(1); tft.setTextColor(C_HI, C_BTN_HI);
  tft.setCursor(191, STAGE_Y + 3); tft.print("MENU");
}

void decodeStageFlash(const uint8_t* data, uint32_t len, bool withToast) {
  if (fbActive) {
    if (jpeg.openFLASH((uint8_t*)data, (int)len, JPEGDrawStageFb)) {
      jpeg.setPixelType(RGB565_BIG_ENDIAN);
      jpeg.decode(0, 0, 0);
      jpeg.close();
      if (withToast) {
        compositeToastIntoFb(millis());
        compositeHomeSetTabIntoFb();
      }
      flushStageFb();
      return;
    }
  }
  selectTft();
  if (jpeg.openFLASH((uint8_t*)data, (int)len, JPEGDrawDirect)) {
    jpeg.setPixelType(RGB565_LITTLE_ENDIAN);
    tft.startWrite();
    jpeg.decode(0, STAGE_Y, 0);
    tft.endWrite();
    jpeg.close();
  }
  if (withToast) drawHomeSetTabDirect();
}

void applyBrightness() {
  uint8_t pwm = (uint8_t)((uint16_t)tcal.bright * 255 / 100);
  if (pwm < 40) pwm = 40;
  analogWrite(TFT_BL, pwm);
}

void drawBarStageBg() {
  decodeStageFlash(BAR_BG_DATA, BAR_BG_LEN, false);
}

void drawBadge(uint8_t id, int16_t x, int16_t y) {
  if (id >= BADGE_COUNT) return;
  selectTft();
  uint32_t off = pgm_read_dword(&BADGE_OFFSETS[id]);
  uint32_t len = pgm_read_dword(&BADGE_LENGTHS[id]);
  if (jpeg.openFLASH((uint8_t*)(BADGE_DATA + off), (int)len, JPEGDrawDirect)) {
    jpeg.setPixelType(RGB565_LITTLE_ENDIAN);
    tft.startWrite();
    jpeg.decode(x, y, 0);
    tft.endWrite();
    jpeg.close();
  }
}

void drawShopItemIcon(uint8_t id, int16_t x, int16_t y) {
  if (id >= ITEM_COUNT) return;
  selectTft();
  uint32_t off = pgm_read_dword(&ITEM_OFFSETS[id]);
  uint32_t len = pgm_read_dword(&ITEM_LENGTHS[id]);
  if (jpeg.openFLASH((uint8_t*)(ITEM_DATA + off), (int)len, JPEGDrawDirect)) {
    jpeg.setPixelType(RGB565_LITTLE_ENDIAN);
    tft.startWrite();
    jpeg.decode(x, y, 0);
    tft.endWrite();
    jpeg.close();
  }
}

void drawToastDirectFallback(uint32_t now) {
  if (fbActive || toastBadge < 0) return;
  if (now >= toastUntilMs) { toastBadge = -1; anim.lastDrawnGlobal = 65535; return; }
  selectTft();
  tft.fillRoundRect(4, STAGE_Y + 4, 154, 46, 6, C_BOX);
  tft.drawRoundRect(4, STAGE_Y + 4, 154, 46, 6, C_GOLD);
  drawBadge((uint8_t)toastBadge, 7, STAGE_Y + 7);
  tft.setTextSize(1);
  tft.setTextColor(C_GOLD, C_BOX);
  tft.setCursor(52, STAGE_Y + 13); tft.print("ACHIEVEMENT!");
  tft.setTextColor(C_TEXT, C_BOX);
  tft.setCursor(52, STAGE_Y + 28); tft.print(BADGE_NAMES[toastBadge]);
}

void drawFrame(uint16_t globalIdx, bool force) {
  if (globalIdx >= TOTAL_FRAMES) globalIdx = 0;
  if (stageBlocked) return;
  if (!force && globalIdx == anim.lastDrawnGlobal) return;
  anim.frameGlobal = globalIdx;
  uint32_t off = pgm_read_dword(&FRAME_OFFSETS[globalIdx]);
  uint32_t len = pgm_read_dword(&FRAME_LENGTHS[globalIdx]);
  decodeStageFlash(ANIM_DATA + off, len, true);
  if (!fbActive) drawToastDirectFallback(millis());
  anim.lastDrawnGlobal = globalIdx;
}

uint16_t scaleDelayBySpeed(uint16_t baseMs) {
  if (tcal.animSpd == 0) return (uint16_t)((uint32_t)baseMs * 130 / 100);
  if (tcal.animSpd == 2) return max((uint16_t)55, (uint16_t)((uint32_t)baseMs * 75 / 100));
  return baseMs;
}

void showStillSplash(uint8_t id, uint32_t durMs, const char* msg) {
  if (id >= STILL_COUNT) id = 0;
  bool prev = stageBlocked;
  stageBlocked = true;
  uint32_t off = pgm_read_dword(&STILL_OFFSETS[id]);
  uint32_t len = pgm_read_dword(&STILL_LENGTHS[id]);
  decodeStageFlash(STILL_DATA + off, len, false);
  setDialog(msg);
  drawDialogFrame();
  triggerLedCelebration(durMs);
  uint32_t st = millis();
  while (millis() - st < durMs) {
    uint32_t now = millis();
    tickDialog(now);
    tickMoodLed(now);
    if (wifiConnected || apActive) server.handleClient();
    // Allow tap-to-skip after 400ms
    if (now - st > 500) {
      int16_t sx, sy;
      if (readScreenTouch(sx, sy)) break;
    }
    delay(8);
  }
  stageBlocked = prev;
  anim.lastDrawnGlobal = 65535;
  lastTouchMs = millis();
}

void showLoadingScreen(uint32_t durMs, const char* msg) {
  bool prev = stageBlocked;
  stageBlocked = false;
  setDialog(msg);
  drawDialogFrame();
  const ClipMeta& m = CLIPS[CLIP_LOADING];
  uint16_t stepMs = scaleDelayBySpeed(m.frameMs);
  uint32_t st = millis(), lastF = 0;
  uint16_t idx = 0;
  while (millis() - st < durMs) {
    uint32_t now = millis();
    if (lastF == 0 || now - lastF >= stepMs) {
      lastF = now;
      drawFrame(m.start + idx, true);
      idx = (idx + 1) % m.count;
    }
    tickDialog(now);
    tickMoodLed(now);
    if (wifiConnected || apActive) server.handleClient();
    delay(3);
  }
  stageBlocked = prev;
}

// ===================== ZERO-FLICKER TYPEWRITER ===============
void wrapDialogOnce() {
  dlgLine1[0] = '\0'; dlgLine2[0] = '\0';
  size_t fl = strlen(dlgFull);
  if (fl > 70) fl = 70;
  if (fl <= 35) {
    memcpy(dlgLine1, dlgFull, fl); dlgLine1[fl] = '\0';
    dlgLen1 = (uint8_t)fl; dlgLen2 = 0;
  } else {
    int sp = 35;
    for (int i = 34; i >= 16; i--) {
      if (dlgFull[i] == ' ') { sp = i; break; }
    }
    int n1 = min(sp, 35);
    memcpy(dlgLine1, dlgFull, n1); dlgLine1[n1] = '\0';
    dlgLen1 = (uint8_t)n1;
    size_t rpos = (size_t)sp;
    while (rpos < fl && dlgFull[rpos] == ' ') rpos++;
    size_t rem = (rpos < fl) ? (fl - rpos) : 0;
    if (rem > 34) rem = 34;
    if (rem > 0) memcpy(dlgLine2, dlgFull + rpos, rem);
    dlgLine2[rem] = '\0';
    dlgLen2 = (uint8_t)rem;
  }
  dlgTotalVis = dlgLen1 + dlgLen2;
}

void setDialog(const char* txt) {
  strncpy(dlgFull, txt, sizeof(dlgFull) - 1);
  dlgFull[sizeof(dlgFull) - 1] = '\0';
  wrapDialogOnce();
  dlgShown = 0;
  dlgLastMs = millis();
  // Hold reading time after typing finishes so lines never flash away in 0.5s
  dlgHoldUntilMs = dlgLastMs + (uint32_t)dlgTotalVis * TYPE_CHAR_MS + DLG_READ_HOLD_MS;
  dlgDirty = true;
}

void drawDialogFrame() {
  selectTft();
  tft.fillRect(0, BOX_Y, SCR_W, BOX_H, C_BOX);
  tft.drawRect(2, BOX_Y + 1, SCR_W - 4, BOX_H - 2, C_BORDER);
  tft.drawRect(4, BOX_Y + 3, SCR_W - 8, BOX_H - 6, 0x518A);
  tft.drawPixel(2, BOX_Y + 1, C_HI);
  tft.drawPixel(SCR_W - 3, BOX_Y + 1, C_HI);
  tft.drawPixel(2, BOX_Y + BOX_H - 2, C_HI);
  tft.drawPixel(SCR_W - 3, BOX_Y + BOX_H - 2, C_HI);
  tft.fillRect(10, BOX_Y, 72, 8, C_BOX);
  tft.setTextSize(1);
  tft.setTextColor(C_PINK, C_BOX);
  tft.setCursor(13, BOX_Y);
  tft.print("FEMME SOULE");
  dlgDirty = false;
  // Redraw already-revealed chars cleanly after chrome clear
  if (dlgShown > 0) {
    uint8_t c1 = min(dlgShown, dlgLen1);
    tft.setTextColor(C_TEXT, C_BOX);
    if (c1 > 0) {
      tft.setCursor(10, BOX_Y + 12);
      for (uint8_t i = 0; i < c1; i++) tft.write((uint8_t)dlgLine1[i]);
    }
    if (dlgShown > dlgLen1) {
      uint8_t c2 = min((uint8_t)(dlgShown - dlgLen1), dlgLen2);
      tft.setCursor(10, BOX_Y + 23);
      for (uint8_t i = 0; i < c2; i++) tft.write((uint8_t)dlgLine2[i]);
    }
  }
}

void drawDialogOneChar(uint8_t idx) {
  selectTft();
  tft.setTextSize(1);
  tft.setTextColor(C_TEXT, C_BOX);
  if (idx < dlgLen1) {
    tft.setCursor(10 + idx * 6, BOX_Y + 12);
    tft.write((uint8_t)dlgLine1[idx]);
  } else {
    uint8_t c2 = idx - dlgLen1;
    if (c2 < dlgLen2) {
      tft.setCursor(10 + c2 * 6, BOX_Y + 23);
      tft.write((uint8_t)dlgLine2[c2]);
    }
  }
}

void tickDialog(uint32_t now) {
  if (dlgDirty) drawDialogFrame();
  if (dlgShown < dlgTotalVis && now - dlgLastMs >= TYPE_CHAR_MS) {
    dlgLastMs = now;
    drawDialogOneChar(dlgShown);
    dlgShown++;
  }
  if (dlgShown >= dlgTotalVis && now - caretMs >= 420) {
    caretMs = now; caretOn = !caretOn;
    selectTft();
    tft.fillTriangle(222, BOX_Y + 26, 228, BOX_Y + 26, 225, BOX_Y + 30, caretOn ? C_HI : C_BOX);
  }
}

// ===================== ACHIEVEMENTS ==========================
void cacheToastBadgeIcon(uint8_t id) {
  toastIconReady = false;
  if (id >= BADGE_COUNT) return;
  uint32_t off = pgm_read_dword(&BADGE_OFFSETS[id]);
  uint32_t len = pgm_read_dword(&BADGE_LENGTHS[id]);
  if (jpeg.openFLASH((uint8_t*)(BADGE_DATA + off), (int)len, JPEGDrawToastIcon)) {
    jpeg.setPixelType(RGB565_BIG_ENDIAN);
    jpeg.decode(0, 0, 0);
    jpeg.close();
    toastIconReady = true;
  }
}

void unlockBadge(uint8_t id) {
  if (id >= BADGE_COUNT) return;
  if (pet.achMask & (1U << id)) return;
  pet.achMask |= (1U << id);
  toastBadge = (int8_t)id;
  toastUntilMs = millis() + 3800;
  cacheToastBadgeIcon(id);
  triggerLedCelebration(1400);
  saveState();
  Serial.printf("ACHIEVEMENT UNLOCKED: %s\n", BADGE_NAMES[id]);
}

// ===================== ANIMATION PLAYER ======================
void scheduleAutoSleep(uint32_t now) {
  uint32_t span = AUTO_SLEEP_MAX_MS - AUTO_SLEEP_MIN_MS;
  nextAutoSleepMs = AUTO_SLEEP_MIN_MS + (uint32_t)(esp_random() % (span + 1));
  lastInteractMs = now;
}

void scheduleNextDecay(uint32_t now) {
  uint32_t span = DECAY_MAX_MS - DECAY_MIN_MS;
  nextDecayMs = now + DECAY_MIN_MS + (uint32_t)(esp_random() % (span + 1));
}

void scheduleNextIdleEvent(uint32_t now) {
  uint32_t span = IDLE_EVENT_MAX_MS - IDLE_EVENT_MIN_MS;
  nextIdleEventMs = now + IDLE_EVENT_MIN_MS + (uint32_t)(esp_random() % (span + 1));
}

// True for all continuous ambient idle expressions (so idle events & auto-sleep work in ANY mood!)
bool isAmbientClip(uint8_t id) {
  return id == CLIP_IDLE || id == CLIP_BLUSH || id == CLIP_SMUG ||
         id == CLIP_DROOL || id == CLIP_SIGH || id == CLIP_SIDEEYE ||
         id == CLIP_YANDERE || id == CLIP_STARE_RED || id == CLIP_GIGGLE;
}

// 3-bar correlated ambient idle selector (MOOD + TIPSY + ENERGY!)
uint8_t pickAmbientClip() {
  if (pet.sleeping) return CLIP_SLEEP;
  if (pet.mood < 30 && pet.tipsy >= 75) return CLIP_STARE_RED; // Wasted + furious!
  if (pet.mood < 30) return CLIP_YANDERE;                      // Very angry (0-29% mood)
  if (pet.tipsy >= 90 && pet.mood <= 76) return CLIP_DROOL;    // Needy cue for 1/2 Special Time boost!
  if (pet.mood < 70) return CLIP_SIDEEYE;                      // Annoyed / upset (30-69% mood)
  if (pet.energy <= 20) return CLIP_SIGH;                      // Exhausted (0-20% energy)
  if (pet.tipsy >= 75) return CLIP_BLUSH;                      // Happy drunk
  if (pet.mood >= 92 && pet.energy >= 40) return CLIP_GIGGLE;  // Ecstatic!
  if (pet.tipsy <= 15 && pet.mood >= 80 && pet.energy >= 50) return CLIP_SMUG; // Sober & cocky
  return CLIP_IDLE;
}

const char* levelTitle() {
  uint16_t i = min((uint16_t)(pet.level - 1), (uint16_t)9);
  return LEVEL_TITLES[i];
}

void startClip(uint8_t id, bool oncePP, uint8_t next1, uint8_t next2) {
  if (id >= CLIP_COUNT) id = CLIP_IDLE;
  anim.clipId = id;
  anim.oncePP = oncePP;
  anim.chain1 = next1;
  anim.chain2 = next2;
  anim.stepIdx = 0;
  anim.dir = 1;
  anim.lastFrameMs = millis();
  anim.clipSeq++;
  anim.frameGlobal = CLIPS[id].start;
  if (!stageBlocked) drawFrame(anim.frameGlobal, true);
}

uint16_t currentFrameDelayMs() {
  const ClipMeta& m = CLIPS[anim.clipId];
  uint16_t base = m.frameMs;
  if (anim.clipId == CLIP_IDLE) {
    if (anim.stepIdx == 0) base = 1350;  // Calm Tamagotchi idle linger
    else if (anim.stepIdx == 5) base = 160;
    else if (anim.stepIdx == 6) base = 140;
  } else if ((anim.clipId == CLIP_PEEK_BOT || anim.clipId == CLIP_PEEK_SIDE) && anim.stepIdx == m.count - 1) {
    base = 900;
  }
  return scaleDelayBySpeed(base);
}

void tickAnimation(uint32_t now) {
  if (stageBlocked) return;
  const ClipMeta& m = CLIPS[anim.clipId];
  if (m.count <= 1) return;
  uint16_t delayMs = currentFrameDelayMs();
  if (now - anim.lastFrameMs < delayMs) return;
  // Drift-free pacing with lag clamp
  if (now - anim.lastFrameMs > (uint32_t)delayMs * 2UL) anim.lastFrameMs = now;
  else anim.lastFrameMs += delayMs;

  bool finished = false;
  if (m.loopMode == 0) {
    if (anim.stepIdx + 1 < m.count) anim.stepIdx++;
    else finished = true;
  } else if (m.loopMode == 1) {
    anim.stepIdx = (anim.stepIdx + 1) % m.count;
  } else {
    int next = (int)anim.stepIdx + anim.dir;
    if (next >= (int)m.count) {
      anim.dir = -1;
      anim.stepIdx = (m.count >= 2) ? (m.count - 2) : 0;
    } else if (next < 0) {
      if (anim.oncePP) finished = true;
      else { anim.dir = 1; anim.stepIdx = (m.count >= 2) ? 1 : 0; }
    } else {
      anim.stepIdx = (uint16_t)next;
    }
  }

  if (finished) {
    uint8_t prev = anim.clipId;
    uint8_t n1 = anim.chain1, n2 = anim.chain2;
    if (n1 < CLIP_COUNT) {
      bool pp = (CLIPS[n1].loopMode == 2 && n1 != CLIP_SLEEP);
      startClip(n1, pp, n2, 255);
      return;
    }
    if (screen == SCR_COIN && coinPhase == COIN_TOSSING) {
      coinPhase = COIN_PICK;
      drawCoinChoice();
      return;
    }
    uint8_t amb = pickAmbientClip();
    if (prev == CLIP_WAKE && amb == CLIP_IDLE) scheduleNextIdleEvent(now);
    startClip(amb, false, 255, 255);
    return;
  }

  bool forceRedraw = (toastBadge >= 0 && now >= toastUntilMs);
  drawFrame(m.start + anim.stepIdx, forceRedraw);
}

// ===================== PERSISTENCE (DIRTY-TRACKED) ===========
void markDirty() { stateDirty = true; }

void saveState() {
  prefs.begin("femmesoule", false);
  prefs.putShort("mood", pet.mood);
  prefs.putShort("tipsy", pet.tipsy);
  prefs.putShort("energy", pet.energy);
  prefs.putUInt("xp", pet.xp);
  prefs.putUShort("level", pet.level);
  prefs.putUInt("pets", pet.pets);
  prefs.putUInt("drinks", pet.drinks);
  prefs.putUInt("pukes", pet.pukes);
  prefs.putUInt("coins", pet.coins);
  prefs.putUShort("chats", pet.chats);
  prefs.putUShort("ach", pet.achMask);
  prefs.putUChar("liver", pet.liverCharges);
  prefs.putUChar("usagi", pet.ownedUsagi);
  prefs.putUShort("shW", pet.shWins);
  prefs.putUInt("shB", pet.shBestMs);
  prefs.putBool("sleep", pet.sleeping);
  if (time(nullptr) > 100000) prefs.putUInt("epoch", (uint32_t)time(nullptr));
  prefs.end();
  stateDirty = false;
  lastSaveMs = millis();
}

void saveStateIfDirty(uint32_t now) {
  if (stateDirty && now - lastSaveMs >= SAVE_INTERVAL_MS) saveState();
}

void loadState() {
  prefs.begin("femmesoule", true);
  pet.mood         = prefs.getShort("mood", 76);
  pet.tipsy        = prefs.getShort("tipsy", 12);
  pet.energy       = prefs.getShort("energy", 90);
  pet.xp           = prefs.getUInt("xp", 0);
  pet.level        = prefs.getUShort("level", 1);
  pet.pets         = prefs.getUInt("pets", 0);
  pet.drinks       = prefs.getUInt("drinks", 0);
  pet.pukes        = prefs.getUInt("pukes", 0);
  pet.coins        = prefs.getUInt("coins", 25);
  pet.chats        = prefs.getUShort("chats", 0);
  pet.achMask      = prefs.getUShort("ach", 0);
  pet.liverCharges = prefs.getUChar("liver", 0);
  pet.ownedUsagi   = prefs.getUChar("usagi", 0);
  pet.shWins       = prefs.getUShort("shW", 0);
  pet.shBestMs     = prefs.getUInt("shB", 0);
  pet.sleeping     = prefs.getBool("sleep", false);
  savedEpoch       = prefs.getUInt("epoch", 0);

  tcal.xMin    = prefs.getShort("cxMin", 240);
  tcal.xMax    = prefs.getShort("cxMax", 3850);
  tcal.yMin    = prefs.getShort("cyMin", 240);
  tcal.yMax    = prefs.getShort("cyMax", 3850);
  tcal.swapXY  = prefs.getUChar("cSwap", 0);
  tcal.flipX   = prefs.getUChar("cFlipX", 0);
  tcal.flipY   = prefs.getUChar("cFlipY", 0);
  tcal.ver     = prefs.getUChar("cVer", 0);
  tcal.tftRot  = prefs.getUChar("cRot", 0);
  tcal.bright  = prefs.getUChar("cBri", 100);
  tcal.animSpd = prefs.getUChar("cSpd", 1);
  tcal.ledOn   = prefs.getUChar("cLed2", 0);  // New key: OFF by default even if upgrading from older save!
  if (tcal.tftRot != 0 && tcal.tftRot != 2) tcal.tftRot = 0;
  if (tcal.bright < 25 || tcal.bright > 100) tcal.bright = 100;
  if (tcal.animSpd > 2) tcal.animSpd = 1;
  savedSsid = prefs.getString("wSsid", "");
  savedPass = prefs.getString("wPass", "");
  prefs.end();
}

void saveWiFiCreds(const String& ssid, const String& pass) {
  savedSsid = ssid;
  savedPass = pass;
  prefs.begin("femmesoule", false);
  prefs.putString("wSsid", ssid);
  prefs.putString("wPass", pass);
  prefs.end();
}

void saveCal() {
  prefs.begin("femmesoule", false);
  prefs.putShort("cxMin", tcal.xMin);
  prefs.putShort("cxMax", tcal.xMax);
  prefs.putShort("cyMin", tcal.yMin);
  prefs.putShort("cyMax", tcal.yMax);
  prefs.putUChar("cSwap", tcal.swapXY);
  prefs.putUChar("cFlipX", tcal.flipX);
  prefs.putUChar("cFlipY", tcal.flipY);
  prefs.putUChar("cVer", CAL_VER);
  prefs.putUChar("cRot", tcal.tftRot);
  prefs.putUChar("cBri", tcal.bright);
  prefs.putUChar("cSpd", tcal.animSpd);
  prefs.putUChar("cLed2", tcal.ledOn);
  prefs.end();
  tcal.ver = CAL_VER;
}

// ===================== 4-CORNER TOUCH CALIBRATION ============
void sortInts(int16_t* a, int n) {
  for (int i = 1; i < n; i++) {
    int16_t key = a[i]; int j = i - 1;
    while (j >= 0 && a[j] > key) { a[j + 1] = a[j]; j--; }
    a[j + 1] = key;
  }
}

bool readRawTouchOnce(int16_t &rx, int16_t &ry, int16_t &rz, int16_t zMin) {
  digitalWrite(TFT_CS, HIGH);
  delayMicroseconds(12);
  if (!ts.touched()) return false;
  TS_Point p = ts.getPoint();
  if (p.z < zMin) return false;
  rx = p.x; ry = p.y; rz = p.z;
  return true;
}

bool readScreenTouch(int16_t &sx, int16_t &sy) {
  int16_t xs[5], ys[5], rz;
  int got = 0;
  for (int tries = 0; tries < 7 && got < 5; tries++) {
    int16_t rx, ry;
    if (readRawTouchOnce(rx, ry, rz, TOUCH_Z_MIN)) {
      xs[got] = rx; ys[got] = ry; got++;
    }
    delayMicroseconds(250);
  }
  if (got < 3) return false;
  sortInts(xs, got); sortInts(ys, got);
  int16_t rx = xs[got / 2], ry = ys[got / 2];
  if (tcal.swapXY) { int16_t tmp = rx; rx = ry; ry = tmp; }
  int32_t spanX = (int32_t)tcal.xMax - (int32_t)tcal.xMin;
  int32_t spanY = (int32_t)tcal.yMax - (int32_t)tcal.yMin;
  if (spanX < 100) spanX = 3600;
  if (spanY < 100) spanY = 3600;
  int32_t mx = ((int32_t)(rx - tcal.xMin) * (SCR_W - 1)) / spanX;
  int32_t my = ((int32_t)(ry - tcal.yMin) * (SCR_H - 1)) / spanY;
  if (tcal.flipX) mx = (SCR_W - 1) - mx;
  if (tcal.flipY) my = (SCR_H - 1) - my;
  sx = (int16_t)constrain((int)mx, 0, SCR_W - 1);
  sy = (int16_t)constrain((int)my, 0, SCR_H - 1);
  return true;
}

bool captureCornerTrimmed(int16_t cx, int16_t cy, const char* stepTxt, int16_t &outX, int16_t &outY) {
  selectTft();
  tft.fillRect(0, 122, SCR_W, 74, C_BG);
  tft.setTextColor(C_PINK, C_BG); tft.setTextSize(1);
  tft.setCursor(42, 134); tft.print("4-CORNER CALIBRATION");
  tft.setTextColor(C_TEXT, C_BG);
  tft.setCursor(32, 152); tft.print(stepTxt);
  tft.setTextColor(C_MUTED, C_BG);
  tft.setCursor(22, 168); tft.print("Press w/ finger center & hold");
  tft.setCursor(22, 182); tft.print("BOOT btn skips to defaults");

  tft.drawCircle(cx, cy, 16, C_PINK);
  tft.drawCircle(cx, cy, 8, C_TEXT);
  tft.drawFastHLine(cx - 20, cy, 41, C_CYAN);
  tft.drawFastVLine(cx, cy - 20, 41, C_CYAN);

  int16_t xs[20], ys[20];
  int settled = 0, got = 0;
  while (got < 20) {
    if (digitalRead(BTN_BOOT) == LOW) return false;
    int16_t rx, ry, rz;
    if (readRawTouchOnce(rx, ry, rz, TOUCH_CAL_Z_MIN)) {
      if (settled < 4) { settled++; delay(16); continue; }
      xs[got] = rx; ys[got] = ry; got++;
    } else settled = 0;
    delay(12);
  }
  sortInts(xs, 20); sortInts(ys, 20);
  int32_t sx = 0, sy = 0;
  for (int i = 5; i < 15; i++) { sx += xs[i]; sy += ys[i]; }
  outX = (int16_t)(sx / 10);
  outY = (int16_t)(sy / 10);

  selectTft();
  tft.fillCircle(cx, cy, 22, C_BG);
  tft.setTextColor(C_GREEN, C_BG);
  tft.setCursor(cx - 6, cy - 3); tft.print("OK");
  int lifted = 0;
  while (lifted < 8) {
    int16_t rx, ry, rz;
    if (readRawTouchOnce(rx, ry, rz, 260)) lifted = 0;
    else lifted++;
    delay(20);
  }
  return true;
}

void runCalibration() {
  stageBlocked = true;
  while (true) {
    selectTft();
    tft.fillScreen(C_BG);
    const int16_t INSET = 42;
    const int16_t px[4] = { INSET, SCR_W - INSET, SCR_W - INSET, INSET };
    const int16_t py[4] = { INSET, INSET, SCR_H - INSET, SCR_H - INSET };
    const char* labels[4] = {
      "1/4: Tap TOP-LEFT target",
      "2/4: Tap TOP-RIGHT target",
      "3/4: Tap BOTTOM-RIGHT",
      "4/4: Tap BOTTOM-LEFT",
    };
    int16_t rx[4], ry[4];
    bool aborted = false;
    for (int i = 0; i < 4; i++) {
      if (!captureCornerTrimmed(px[i], py[i], labels[i], rx[i], ry[i])) { aborted = true; break; }
    }
    if (aborted) { saveCal(); break; }

    int32_t dXh = ((int32_t)(rx[1] + rx[2]) - (int32_t)(rx[0] + rx[3])) / 2;
    int32_t dYh = ((int32_t)(ry[1] + ry[2]) - (int32_t)(ry[0] + ry[3])) / 2;
    int32_t dXv = ((int32_t)(rx[2] + rx[3]) - (int32_t)(rx[0] + rx[1])) / 2;
    int32_t dYv = ((int32_t)(ry[2] + ry[3]) - (int32_t)(ry[0] + ry[1])) / 2;

    tcal.swapXY = ((labs(dYh) + labs(dXv)) > (labs(dXh) + labs(dYv))) ? 1 : 0;
    int32_t lx  = tcal.swapXY ? (ry[0] + ry[3]) / 2 : (rx[0] + rx[3]) / 2;
    int32_t rxA = tcal.swapXY ? (ry[1] + ry[2]) / 2 : (rx[1] + rx[2]) / 2;
    int32_t ty  = tcal.swapXY ? (rx[0] + rx[1]) / 2 : (ry[0] + ry[1]) / 2;
    int32_t by  = tcal.swapXY ? (rx[2] + rx[3]) / 2 : (ry[2] + ry[3]) / 2;

    if (labs(rxA - lx) < 420 || labs(by - ty) < 420) {
      selectTft(); tft.fillScreen(C_BG);
      tft.setTextColor(C_RED); tft.setCursor(32, 148);
      tft.print("Span too small! Retrying...");
      delay(1100);
      continue;
    }

    tcal.flipX = (rxA < lx) ? 1 : 0;
    tcal.flipY = (by < ty) ? 1 : 0;
    int32_t rawX0 = min(lx, rxA), rawX1 = max(lx, rxA);
    int32_t rawY0 = min(ty, by), rawY1 = max(ty, by);
    float fX = (float)INSET / (float)(SCR_W - 1 - 2 * INSET);
    float fY = (float)INSET / (float)(SCR_H - 1 - 2 * INSET);
    tcal.xMin = (int16_t)(rawX0 - (rawX1 - rawX0) * fX);
    tcal.xMax = (int16_t)(rawX1 + (rawX1 - rawX0) * fX);
    tcal.yMin = (int16_t)(rawY0 - (rawY1 - rawY0) * fY);
    tcal.yMax = (int16_t)(rawY1 + (rawY1 - rawY0) * fY);

    selectTft();
    tft.fillScreen(C_BG);
    tft.setTextColor(C_GREEN); tft.setCursor(38, 16); tft.print("TEST YOUR TOUCH ACCURACY");
    tft.setTextColor(C_MUTED); tft.setCursor(16, 32); tft.print("Tap anywhere or press BOOT=SAVE");
    tft.setCursor(16, 46); tft.printf("swap=%d fX=%d fY=%d", tcal.swapXY, tcal.flipX, tcal.flipY);

    tft.fillRoundRect(12, 248, 102, 50, 8, C_BTN);
    tft.drawRoundRect(12, 248, 102, 50, 8, C_AMBER);
    tft.setTextColor(C_TEXT); tft.setCursor(46, 268); tft.print("RETRY");
    tft.fillRoundRect(126, 248, 102, 50, 8, C_BTN_HI);
    tft.drawRoundRect(126, 248, 102, 50, 8, C_GREEN);
    tft.setTextColor(C_GREEN); tft.setCursor(150, 268); tft.print("SAVE & GO");

    bool retry = false;
    while (true) {
      if (digitalRead(BTN_BOOT) == LOW || digitalRead(BTN_2) == LOW) { retry = false; break; }
      if (digitalRead(BTN_4) == LOW) { retry = true; break; }
      int16_t sx, sy;
      if (readScreenTouch(sx, sy)) {
        if (sy >= 244 && sx < 120) { retry = true; break; }
        if (sy >= 244 && sx >= 120) { retry = false; break; }
        selectTft();
        tft.fillCircle(sx, sy, 5, C_CYAN);
        tft.fillRect(142, 46, 90, 10, C_BG);
        tft.setTextColor(C_CYAN, C_BG); tft.setCursor(142, 46);
        tft.printf("%3d,%3d", sx, sy);
        delay(45);
      }
      delay(10);
    }
    while (digitalRead(BTN_BOOT) == LOW || digitalRead(BTN_2) == LOW || digitalRead(BTN_4) == LOW) delay(20);
    if (!retry) { saveCal(); break; }
  }
  stageBlocked = false;
  anim.lastDrawnGlobal = 65535;
  lastTouchMs = millis();
}

// ===================== TIME & PROGRESSION ====================
String getTimeStr() {
  if (time(nullptr) < 100000) return "--:--";
  struct tm tmInfo;
  if (!getLocalTime(&tmInfo, 5)) return "--:--";
  char buf[8];
  snprintf(buf, sizeof(buf), "%02d:%02d", tmInfo.tm_hour, tmInfo.tm_min);
  return String(buf);
}

int16_t applyTipsyGain(int16_t rawGain) {
  if (pet.liverCharges > 0) {
    pet.liverCharges--;
    return (int16_t)((rawGain + 1) / 2);
  }
  return rawGain;
}

// Higher tipsy gently lowers mood toward 70% at 100% tipsy (very rare 1/12 dip to 50%)
void applyTipsyMoodRule() {
  if (pet.tipsy >= 100) {
    int cap = ((esp_random() % 12) == 0) ? 50 : 70;
    if (pet.mood > cap) pet.mood = (int16_t)cap;
  } else if (pet.tipsy >= 65) {
    int cap = 96 - (((int)pet.tipsy - 65) * 26) / 35;  // 65->96, 85->81, 96->73
    if (pet.mood > cap) pet.mood = (int16_t)cap;
  }
}

// Special Time boosted state: close to/at 100% tipsy & mood dipped -> 1/2 chance, 0 energy needed!
bool isSpecialBoostActive() {
  return (pet.tipsy >= 90 && pet.mood <= 76);
}

bool addXp(uint16_t amt) {
  pet.xp += amt;
  uint32_t needed = (uint32_t)pet.level * 300UL;
  if (pet.xp >= needed) {
    pet.xp -= needed;
    pet.level++;
    pet.coins += 20;
    triggerLedCelebration(1600);
    if (pet.level >= 5) unlockBadge(10);
    if (pet.level >= 10) unlockBadge(11);
    saveState();
    return true;
  }
  if (pet.coins >= 100) unlockBadge(9);
  markDirty();
  return false;
}

// EXACT puke milestones: 5->01, 12->02, 19->03, 27->04+05, 50->05!
bool checkAndTriggerPukeMilestone(bool wasSleeping) {
  uint8_t pukeClip = 255;
  uint8_t badgeId = 255;
  const char* msg = "";

  if (pet.drinks == 5)       { pukeClip = CLIP_PUKE_01; badgeId = 1; msg = "5 SHOTS!! URGH... Puke #1!"; }
  else if (pet.drinks == 12) { pukeClip = CLIP_PUKE_02; badgeId = 2; msg = "12 SHOTS!! Slamming over! Puke #2!"; }
  else if (pet.drinks == 19) { pukeClip = CLIP_PUKE_03; badgeId = 3; msg = "19 SHOTS!! Can't hold it! Puke #3!"; }
  else if (pet.drinks == 27) { pukeClip = CLIP_PUKE_04; badgeId = 4; msg = "27 SHOTS!! FULL CHAOS!! Puke #4!"; }
  else if (pet.drinks == 50) { pukeClip = CLIP_PUKE_05; badgeId = 5; msg = "50 SHOTS!! SOUL LEFT BODY!!"; }
  else if (pet.drinks > 50 && (pet.drinks - 50) % 15 == 0) {
    uint8_t rot[5] = { CLIP_PUKE_01, CLIP_PUKE_02, CLIP_PUKE_03, CLIP_PUKE_04, CLIP_PUKE_05 };
    pukeClip = rot[(pet.drinks / 15) % 5];
    msg = "Pandemonium overload!! BLAAARGH!";
  }

  if (pukeClip == 255) return false;

  pet.pukes++;
  pet.tipsy = 32;
  pet.energy = (int16_t)constrain((int)pet.energy - 10, 0, 100);
  pet.mood   = (int16_t)constrain((int)pet.mood - 6, 0, 100);
  setDialog(msg);
  if (badgeId < BADGE_COUNT) unlockBadge(badgeId);

  uint8_t after = (pukeClip == CLIP_PUKE_04) ? CLIP_PUKE_05 : 255;
  if (wasSleeping) startClip(CLIP_WAKE, false, pukeClip, after);
  else startClip(pukeClip, false, after, 255);
  markDirty();
  return true;
}

// ===================== ACTIONS ===============================
void performAction(const String& act) {
  uint32_t now = millis();
  bool wasSleeping = pet.sleeping;
  if (act == "game" || act == "play") { openGameMenu(); return; }
  if (act == "ask")  { openAskDialog(); return; }
  if (act == "shop") { openShopMenu(); return; }
  if (act == "special") { openSpecialTimePrompt(); return; }

  if (screen != SCR_HOME) {
    screen = SCR_HOME;
    stageBlocked = false;
    drawStaticChrome();
  }

  if (act == "pet") {
    pet.pets++;
    scheduleAutoSleep(now);
    scheduleNextIdleEvent(now);
    if (wasSleeping) {
      pet.sleeping = false;
      pet.mood = (int16_t)constrain((int)pet.mood + 6, 0, 100);
      setDialog("GAH! D-Darling?! Don't sneak up!");
      bool lvl = addXp(8);
      startClip(CLIP_WAKE, false, lvl ? CLIP_VICTORY : 255, 255);
    } else {
      // State-correlated pat reactions!
      int16_t gain = 9;
      uint8_t pick = CLIP_HAPPY;
      if (pet.mood < 30) {
        gain = 4;  // Very angry — stubborn to calm down!
        pick = (esp_random() % 2 == 0) ? CLIP_STARE_RED : CLIP_YANDERE;
        setDialog(pickNonRepeat(LOW_MOOD_QUOTES, 5, lastLowQ));
      } else if (pet.energy <= 20) {
        gain = 4;  // Too exhausted for big cheers
        pick = CLIP_SIGH;
        setDialog("So tired... Nap or H2O, Darling.");
      } else if (pet.mood < 70) {
        gain = 7;  // Annoyed, slowly warming back up
        const uint8_t aPool[3] = { CLIP_SIDEEYE, CLIP_SMUG, CLIP_FLUSTER };
        pick = aPool[patIdx++ % 3];
      } else {
        const uint8_t pool[] = {
          CLIP_HAPPY, CLIP_FLUSTER, CLIP_SMUG, CLIP_BLUSH,
          CLIP_GIGGLE, CLIP_RESULT_C, CLIP_HORNS, CLIP_FLIP_GLASS,
        };
        pick = pool[patIdx++ % (sizeof(pool) / sizeof(pool[0]))];
      }
      pet.mood = (int16_t)constrain((int)pet.mood + gain, 0, 100);
      bool lvl = addXp(10);
      if (lvl) {
        showStillSplash(stillIdx++ % STILL_COUNT, 2600, "LEVEL UP! +20 coins, Darling!!");
        startClip(CLIP_VICTORY, false, 255, 255);
      } else {
        startClip(pick, (CLIPS[pick].loopMode == 2), 255, 255);
      }
    }
    markDirty();
  } else if (act == "water" || act == "feed") {
    pet.sleeping = false;
    lastInteractMs = now;
    scheduleNextIdleEvent(now);
    scheduleAutoSleep(now);
    pet.tipsy  = (int16_t)constrain((int)pet.tipsy - 28, 0, 100);
    pet.energy = (int16_t)constrain((int)pet.energy + 22, 0, 100);
    pet.mood   = (int16_t)constrain((int)pet.mood + 6, 0, 100);
    setDialog(pickNonRepeat(WATER_QUOTES, 4, lastWQ));
    bool lvl = addXp(10);
    if (lvl) showStillSplash(stillIdx++ % STILL_COUNT, 2600, "LEVEL UP! +20 coins!");
    if (wasSleeping) startClip(CLIP_WAKE, false, CLIP_WATER, lvl ? CLIP_VICTORY : 255);
    else startClip(CLIP_WATER, false, lvl ? CLIP_VICTORY : 255, 255);
    markDirty();
  } else if (act == "shot" || act == "drink") {
    pet.sleeping = false;
    lastInteractMs = now;
    scheduleNextIdleEvent(now);
    scheduleAutoSleep(now);
    pet.drinks++;
    unlockBadge(0);
    pet.tipsy = (int16_t)constrain((int)pet.tipsy + applyTipsyGain(12), 0, 100);
    if (pet.tipsy < 65) pet.mood = (int16_t)constrain((int)pet.mood + 10, 0, 100);
    applyTipsyMoodRule();
    bool lvl = addXp(pet.drinks >= 20 ? 22 : 14);

    if (!checkAndTriggerPukeMilestone(wasSleeping)) {
      uint8_t dClip;
      if (pet.drinks < 20) {
        const uint8_t pAll[10] = {
          CLIP_DRINK_A1, CLIP_DRINK_A2, CLIP_DRINK_B1, CLIP_DRINK_B2, CLIP_DRINK_C1, CLIP_DRINK_C2,
          CLIP_CHEERS_A, CLIP_CHEERS_B, CLIP_CHEERS_C1, CLIP_CHEERS_C2
        };
        dClip = pAll[esp_random() % 10];
      } else {
        const uint8_t pHeavy[5] = {
          CLIP_CHEERS_B, CLIP_CHEERS_C1, CLIP_CHEERS_C2, CLIP_DRINK_C1, CLIP_DRINK_C2
        };
        dClip = pHeavy[esp_random() % 5];
      }
      uint8_t darlingFollow = (esp_random() % 2 == 0) ? CLIP_D_DRINK : CLIP_D_CHEERS;
      const char* line = (pet.drinks >= 20)
        ? pickNonRepeat(DRINK_HIGH_QUOTES, 6, lastDHQ)
        : pickNonRepeat(DRINK_LOW_QUOTES, 6, lastDLQ);
      setDialog(line);
      if (lvl) showStillSplash(stillIdx++ % STILL_COUNT, 2600, "LEVEL UP! +20 coins, Darling!!");
      if (wasSleeping) startClip(CLIP_WAKE, false, dClip, darlingFollow);
      else startClip(dClip, false, darlingFollow, lvl ? CLIP_VICTORY : 255);
    }
    markDirty();
  } else if (act == "kiss") {
    pet.sleeping = false;
    lastInteractMs = now;
    scheduleNextIdleEvent(now);
    pet.energy = (int16_t)constrain((int)pet.energy - 10, 0, 100);
    pet.mood   = (int16_t)constrain((int)pet.mood + 25, 0, 100);
    unlockBadge(6);
    setDialog("Mwah~ Pukey Kiss! Forever, Darling!");
    addXp(20);
    startClip(CLIP_D_KISS, false, CLIP_ACCEPT, 255);
    saveState();
  } else if (act == "nap" || act == "sleep") {
    pet.sleeping = !pet.sleeping;
    if (pet.sleeping) {
      setDialog("zzz... don't wake me, Darling...");
      startClip(CLIP_SLEEP, false, 255, 255);
    } else {
      lastInteractMs = now;
      scheduleNextIdleEvent(now);
      setDialog("WHOA!! I'm up! Pour a shot?");
      startClip(CLIP_WAKE, false, 255, 255);
    }
    markDirty();
  } else if (act == "reset") {
    pet.mood = 76; pet.tipsy = 12; pet.energy = 90;
    pet.xp = 0; pet.level = 1; pet.pets = 0; pet.drinks = 0;
    pet.pukes = 0; pet.coins = 25; pet.chats = 0; pet.achMask = 0;
    pet.liverCharges = 0; pet.ownedUsagi = 0; pet.shWins = 0; pet.shBestMs = 0;
    pet.sleeping = false;
    resetConfirmArmed = false;
    lastInteractMs = now;
    scheduleNextIdleEvent(now);
    setDialog("Fresh tab at Pandemonium, Darling!");
    startClip(CLIP_WAKE, false, 255, 255);
    saveState();
  } else if (act.startsWith("buy_")) {
    buyShopItem((uint8_t)act.substring(4).toInt(), false);
    return;
  }

  hudDirty = true;
}

// ===================== BAR SHOP (COINS SINK!) ================
void buyShopItem(uint8_t idx, bool stayInShop) {
  if (idx >= 4) return;
  if (idx == 3 && pet.ownedUsagi) {
    setDialog("You already gifted Usagi Plush!");
    if (stayInShop) drawShopMenu();
    return;
  }
  uint16_t price = SHOP_ITEMS[idx].price;
  if (pet.coins < price) {
    char m[64];
    snprintf(m, sizeof(m), "Need %uc more for %s!", (unsigned)(price - pet.coins), SHOP_ITEMS[idx].name);
    setDialog(m);
    if (stayInShop) drawShopMenu();
    return;
  }

  pet.coins -= price;
  pet.sleeping = false;
  lastInteractMs = millis();

  if (idx == 0) {
    // Water Chaser
    pet.tipsy  = (int16_t)constrain((int)pet.tipsy - 45, 0, 100);
    pet.energy = (int16_t)constrain((int)pet.energy + 40, 0, 100);
    pet.mood   = (int16_t)constrain((int)pet.mood + 10, 0, 100);
    screen = SCR_HOME; stageBlocked = false;
    setDialog("Premium Water Chaser! -45T +40E!");
    drawStaticChrome();
    startClip(CLIP_WATER, false, CLIP_HAPPY, 255);
  } else if (idx == 1) {
    // Hellspirytus
    pet.drinks++;
    unlockBadge(0);
    pet.tipsy = (int16_t)constrain((int)pet.tipsy + applyTipsyGain(20), 0, 100);
    pet.mood  = (int16_t)constrain((int)pet.mood + 25, 0, 100);
    applyTipsyMoodRule();
    bool lvl = addXp(36);
    screen = SCR_HOME; stageBlocked = false;
    drawStaticChrome();
    if (!checkAndTriggerPukeMilestone(false)) {
      setDialog("HELLSPIRYTUS ABV 9!! 2x XP!!");
      if (lvl) showStillSplash(stillIdx++ % STILL_COUNT, 2600, "LEVEL UP! +20 coins!");
      startClip(CLIP_CHEERS_C2, false, CLIP_D_DRINK, lvl ? CLIP_VICTORY : 255);
    }
  } else if (idx == 2) {
    // Demon Liver passive buff (10 shots at half tipsy!)
    pet.liverCharges = (uint8_t)min((int)pet.liverCharges + 10, 99);
    triggerLedCelebration(900);
    char m[64];
    snprintf(m, sizeof(m), "Demon Liver! %u shots at 1/2 tipsy!", pet.liverCharges);
    setDialog(m);
    if (stayInShop) { drawShopMenu(); }
    else { screen = SCR_HOME; stageBlocked = false; drawStaticChrome(); startClip(CLIP_SMUG, true, 255, 255); }
  } else {
    // Usagi Plush permanent gift!
    pet.ownedUsagi = 1;
    pet.mood = (int16_t)constrain((int)pet.mood + 40, 0, 100);
    addXp(50);
    unlockBadge(15);
    screen = SCR_HOME; stageBlocked = false;
    drawStaticChrome();
    setDialog("For me?! Usagi Plush!! Love it~");
    startClip(CLIP_ACCEPT, false, CLIP_HAPPY, 255);
  }
  saveState();
  hudDirty = true;
}

void drawShopMenu() {
  screen = SCR_SHOP;
  stageBlocked = true;
  drawBarStageBg();
  selectTft();
  tft.fillRect(6, STAGE_Y + 3, 228, 13, C_BOX);
  tft.setTextSize(1); tft.setTextColor(C_GOLD, C_BOX);
  tft.setCursor(12, STAGE_Y + 6);
  tft.printf("BAR SHOP  Coins:%lu  Liver:x%u", (unsigned long)pet.coins, pet.liverCharges);

  for (uint8_t i = 0; i < 4; i++) {
    int16_t col = i % 2, row = i / 2;
    int16_t bx = 6 + col * 116, by = STAGE_Y + 20 + row * 64;
    bool owned = (i == 3 && pet.ownedUsagi);
    bool afford = (pet.coins >= SHOP_ITEMS[i].price);
    tft.fillRoundRect(bx, by, 112, 58, 6, owned ? C_BOX : (afford ? C_BTN_HI : C_BTN));
    tft.drawRoundRect(bx, by, 112, 58, 6, owned ? C_GREEN : (afford ? SHOP_ITEMS[i].accent : 0x4A49));
    drawShopItemIcon(i, bx + 4, by + 9);
    tft.setTextSize(1);
    tft.setTextColor(owned ? C_GREEN : C_TEXT);
    tft.setCursor(bx + 47, by + 9);
    tft.print(SHOP_ITEMS[i].shortName);
    tft.setTextColor(C_MUTED);
    tft.setCursor(bx + 47, by + 25);
    tft.print(SHOP_ITEMS[i].desc);
    tft.setTextColor(owned ? C_GREEN : (afford ? C_GOLD : C_RED));
    tft.setCursor(bx + 47, by + 41);
    if (owned) tft.print("OWNED!");
    else tft.printf("%uc", SHOP_ITEMS[i].price);
  }

  tft.fillRoundRect(36, STAGE_Y + 152, 168, 30, 7, C_BOX);
  tft.drawRoundRect(36, STAGE_Y + 152, 168, 30, 7, C_PINK);
  tft.setTextColor(C_TEXT); tft.setCursor(108, STAGE_Y + 163); tft.print("BACK");
  setDialog("Spend earned coins on real items!");
  lastTouchMs = millis();
}

void openShopMenu() {
  pet.sleeping = false;
  lastInteractMs = millis();
  menuCursor = 0;
  drawShopMenu();
}

// ===================== CHUNKY SCROLLABLE MENUS ===============
static const uint8_t GAME_ITEM_COUNT = 7;
static const uint8_t MENU_VISIBLE    = 4;
static const uint8_t SETTING_COUNT   = 11;

void drawRightScrollButtons(bool canUp, bool canDn) {
  selectTft();
  tft.fillRoundRect(184, STAGE_Y + 6, 52, 68, 7, canUp ? C_BTN_HI : C_BOX);
  tft.drawRoundRect(184, STAGE_Y + 6, 52, 68, 7, canUp ? C_HI : 0x39E7);
  tft.fillTriangle(210, STAGE_Y + 24, 196, STAGE_Y + 42, 224, STAGE_Y + 42, canUp ? C_HI : 0x4A49);
  tft.setTextSize(1); tft.setTextColor(canUp ? C_TEXT : 0x528A);
  tft.setCursor(204, STAGE_Y + 50); tft.print("UP");

  tft.fillRoundRect(184, STAGE_Y + 78, 52, 68, 7, canDn ? C_BTN_HI : C_BOX);
  tft.drawRoundRect(184, STAGE_Y + 78, 52, 68, 7, canDn ? C_HI : 0x39E7);
  tft.fillTriangle(210, STAGE_Y + 124, 196, STAGE_Y + 106, 224, STAGE_Y + 106, canDn ? C_HI : 0x4A49);
  tft.setTextSize(1); tft.setTextColor(canDn ? C_TEXT : 0x528A);
  tft.setCursor(204, STAGE_Y + 90); tft.print("DN");

  tft.fillRoundRect(36, STAGE_Y + 152, 168, 30, 7, C_BOX);
  tft.drawRoundRect(36, STAGE_Y + 152, 168, 30, 7, C_MUTED);
  tft.setTextColor(C_TEXT); tft.setCursor(108, STAGE_Y + 163); tft.print("BACK");
}

void clampScroll(uint8_t &cursor, uint8_t &scroll, uint8_t total) {
  if (cursor >= total) cursor = total - 1;
  if (cursor < scroll) scroll = cursor;
  if (cursor >= scroll + MENU_VISIBLE) scroll = cursor - MENU_VISIBLE + 1;
  if (total > MENU_VISIBLE && scroll > total - MENU_VISIBLE) scroll = total - MENU_VISIBLE;
  if (total <= MENU_VISIBLE) scroll = 0;
}

void drawGameMenu() {
  screen = SCR_GAME_MENU;
  stageBlocked = true;
  clampScroll(menuCursor, gameScroll, GAME_ITEM_COUNT);
  drawBarStageBg();
  selectTft();

  const char* items[GAME_ITEM_COUNT] = {
    "SHOT BLASTER (-20E)",
    "3-CUP SHOTS  (-18E)",
    "COIN TOSS    (-12E)",
    "RUSSIAN SHOT (-15E)",
    "PUKEY KISS   (-10E)",
    "SPECIAL TIME (-15E)",
    "BAR SHOP     (COINS)",
  };
  uint16_t cols[GAME_ITEM_COUNT] = { C_CYAN, C_PINK, C_GOLD, C_RED, C_HI, 0xF81F, C_GREEN };

  for (uint8_t row = 0; row < MENU_VISIBLE; row++) {
    uint8_t i = gameScroll + row;
    int16_t ry = STAGE_Y + 6 + row * 36;
    bool sel = (i == menuCursor);
    tft.fillRoundRect(6, ry, 174, 32, 6, sel ? C_BTN_HI : C_BTN);
    tft.drawRoundRect(6, ry, 174, 32, 6, sel ? C_TEXT : cols[i]);
    tft.setTextSize(1); tft.setTextColor(sel ? C_HI : C_TEXT);
    tft.setCursor(14, ry + 12); tft.print(items[i]);
  }
  drawRightScrollButtons(gameScroll > 0, gameScroll + MENU_VISIBLE < GAME_ITEM_COUNT);
  drawTopBar(false);
  char hint[44];
  snprintf(hint, sizeof(hint), "Games %u-%u/%u (UP/DN or swipe)", gameScroll + 1, gameScroll + MENU_VISIBLE, GAME_ITEM_COUNT);
  setDialog(hint);
  lastTouchMs = millis();
}

void openGameMenu() {
  pet.sleeping = false;
  menuCursor = 0;
  gameScroll = 0;
  lastInteractMs = millis();
  showLoadingScreen(520, "Opening Pandemonium table...");
  drawGameMenu();
}

void launchGameByIndex(uint8_t idx) {
  if (idx == 0) startShotBlaster();
  else if (idx == 1) startCupsGame();
  else if (idx == 2) startCoinGame();
  else if (idx == 3) startRussianShotGame();
  else if (idx == 4) performAction("kiss");
  else if (idx == 5) openSpecialTimePrompt();
  else openShopMenu();
}

void drawSettingsMenu() {
  screen = SCR_SETTINGS;
  stageBlocked = true;
  clampScroll(menuCursor, setScroll, SETTING_COUNT);
  selectTft();
  tft.fillRect(0, STAGE_Y, SCR_W, 188, C_BG);

  char briLbl[24], spdLbl[24], ledLbl[20], achLbl[24];
  uint8_t got = 0;
  for (int i = 0; i < BADGE_COUNT; i++) if (pet.achMask & (1U << i)) got++;
  const char* spdName = (tcal.animSpd == 0) ? "SLOW" : (tcal.animSpd == 2 ? "FAST" : "NORM");
  snprintf(briLbl, sizeof(briLbl), "BRIGHTNESS: %u%%", tcal.bright);
  snprintf(spdLbl, sizeof(spdLbl), "ANIM SPEED: %s", spdName);
  snprintf(ledLbl, sizeof(ledLbl), "RGB LED: %s", tcal.ledOn ? "ON" : "OFF");
  snprintf(achLbl, sizeof(achLbl), "BADGES (%u/%u)", got, BADGE_COUNT);

  const bool confirmOn = resetConfirmArmed && (millis() < resetConfirmUntilMs);
  if (!confirmOn) resetConfirmArmed = false;

  const char* labels[SETTING_COUNT] = {
    "HOTSPOT WI-FI (PHONE)",
    "WIFI SCAN (ON SCREEN)",
    "BAR SHOP (ITEMS)",
    achLbl,
    "STATS & INFO",
    briLbl,
    spdLbl,
    ledLbl,
    "RECALIBRATE TOUCH",
    "FLIP SCREEN 180",
    confirmOn ? "TAP AGAIN TO RESET!" : "RESET SAVE DATA",
  };
  uint16_t acc[SETTING_COUNT] = {
    C_GREEN, C_CYAN, C_GOLD, C_GOLD, C_HI, C_AMBER, C_CYAN, C_PINK, C_PINK, C_MUTED, C_RED
  };

  for (uint8_t row = 0; row < MENU_VISIBLE; row++) {
    uint8_t i = setScroll + row;
    int16_t ry = STAGE_Y + 6 + row * 36;
    bool sel = (i == menuCursor);
    bool danger = (i == 10 && confirmOn);
    tft.fillRoundRect(6, ry, 174, 32, 6, danger ? C_RED : (sel ? C_BTN_HI : C_BTN));
    tft.drawRoundRect(6, ry, 174, 32, 6, sel ? C_TEXT : acc[i]);
    tft.setTextSize(1);
    tft.setTextColor(danger ? C_BG : (sel ? C_HI : C_TEXT));
    tft.setCursor(14, ry + 12);
    tft.print(labels[i]);
  }
  drawRightScrollButtons(setScroll > 0, setScroll + MENU_VISIBLE < SETTING_COUNT);

  drawTopBar(false);
  char msg[46];
  snprintf(msg, sizeof(msg), "Set %u-%u/%u  IP:%s", setScroll + 1, setScroll + MENU_VISIBLE, SETTING_COUNT,
           wifiConnected ? WiFi.localIP().toString().c_str() : (apActive ? "192.168.4.1" : "OFF"));
  setDialog(msg);
  lastTouchMs = millis();
}

void execSettingItem(uint8_t idx) {
  if (idx == 0) startSetupHotspot();
  else if (idx == 1) scanWifiWithLoading();
  else if (idx == 2) openShopMenu();
  else if (idx == 3) { achPage = 0; drawAchievements(); }
  else if (idx == 4) drawStatsScreen();
  else if (idx == 5) { tcal.bright = (tcal.bright <= 25) ? 100 : (tcal.bright - 25); applyBrightness(); saveCal(); drawSettingsMenu(); }
  else if (idx == 6) { tcal.animSpd = (uint8_t)((tcal.animSpd + 1) % 3); saveCal(); drawSettingsMenu(); }
  else if (idx == 7) {
    tcal.ledOn = tcal.ledOn ? 0 : 1;
    saveCal();
    if (tcal.ledOn) {
      writeRgbForce(64, 12, 42);
      triggerLedCelebration(1200);
    } else {
      ledRainbowUntilMs = 0;
      writeRgbForce(0, 0, 0);
    }
    drawSettingsMenu();
    setDialog(tcal.ledOn ? "RGB LED ON (WS2812 GPIO 27)" : "RGB LED OFF (PWR LED stays on)");
  }
  else if (idx == 8) { runCalibration(); screen = SCR_HOME; drawStaticChrome(); startClip(pickAmbientClip(), false, 255, 255); }
  else if (idx == 9) { tcal.tftRot = (tcal.tftRot == 0) ? 2 : 0; tft.setRotation(tcal.tftRot); saveCal(); runCalibration(); screen = SCR_HOME; drawStaticChrome(); startClip(pickAmbientClip(), false, 255, 255); }
  else {
    if (resetConfirmArmed && millis() < resetConfirmUntilMs) {
      performAction("reset");
    } else {
      resetConfirmArmed = true;
      resetConfirmUntilMs = millis() + 4000UL;
      drawSettingsMenu();
      setDialog("WARNING: Tap RESET again in 4s!");
    }
  }
}

void drawStatsScreen() {
  screen = SCR_STATS;
  stageBlocked = true;
  selectTft();
  tft.fillRect(0, STAGE_Y, SCR_W, 188, C_BG);
  tft.drawRect(2, STAGE_Y + 2, SCR_W - 4, 184, C_CYAN);

  uint8_t got = 0;
  for (int i = 0; i < BADGE_COUNT; i++) if (pet.achMask & (1U << i)) got++;
  uint32_t needed = (uint32_t)pet.level * 300UL;

  tft.setTextSize(1);
  tft.setTextColor(C_HI);
  tft.setCursor(10, STAGE_Y + 10);
  tft.printf("Lv.%u %s", pet.level, levelTitle());

  // Crisp XP progress bar
  tft.drawRect(10, STAGE_Y + 22, 220, 9, C_BORDER);
  int16_t fw = (int16_t)(218UL * min(pet.xp, needed) / max(needed, 1UL));
  if (fw > 0) tft.fillRect(11, STAGE_Y + 23, fw, 7, C_GREEN);
  tft.setTextColor(C_MUTED); tft.setCursor(10, STAGE_Y + 34);
  tft.printf("XP: %lu / %lu", (unsigned long)pet.xp, (unsigned long)needed);

  tft.setTextColor(C_TEXT);
  tft.setCursor(10, STAGE_Y + 50);
  tft.printf("Shots:%lu  Pukes:%lu  Pets:%lu", (unsigned long)pet.drinks, (unsigned long)pet.pukes, (unsigned long)pet.pets);
  tft.setCursor(10, STAGE_Y + 64);
  tft.printf("Chats:%u  Badges:%u/%u", pet.chats, got, BADGE_COUNT);
  tft.setTextColor(C_GOLD);
  tft.setCursor(10, STAGE_Y + 78);
  tft.printf("Liver Buff:%ux  Usagi:%s", pet.liverCharges, pet.ownedUsagi ? "OWNED" : "NO");
  tft.setTextColor(C_PINK);
  tft.setCursor(10, STAGE_Y + 92);
  if (pet.shBestMs > 0) tft.printf("Blaster Wins:%u  Best:%lu.%lus", pet.shWins, (unsigned long)(pet.shBestMs / 1000), (unsigned long)((pet.shBestMs % 1000) / 100));
  else tft.printf("Blaster Wins:%u  Best:--", pet.shWins);

  tft.drawFastHLine(10, STAGE_Y + 106, 220, 0x4128);
  tft.setTextColor(C_CYAN);
  tft.setCursor(10, STAGE_Y + 114);
  tft.printf("FPS:%.1f  FB:%s", currentFps, fbActive ? "PSRAM" : "SPI");
  tft.setCursor(10, STAGE_Y + 128);
  tft.printf("PSRAM:%.2fMB  Up:%lum", (float)ESP.getFreePsram() / 1048576.0f, (unsigned long)(millis() / 60000UL));
  tft.setCursor(10, STAGE_Y + 142);
  if (wifiConnected) tft.printf("IP:%s (%lddBm)", WiFi.localIP().toString().c_str(), (long)WiFi.RSSI());
  else if (apActive) tft.print("AP: FemmeSoule-Setup 192.168.4.1");
  else tft.print("WiFi: Offline (Gear->HOTSPOT)");

  tft.fillRoundRect(36, STAGE_Y + 154, 168, 28, 7, C_BOX);
  tft.drawRoundRect(36, STAGE_Y + 154, 168, 28, 7, C_CYAN);
  tft.setTextColor(C_TEXT); tft.setCursor(108, STAGE_Y + 164); tft.print("BACK");
  setDialog("Live stats & hardware diagnostics!");
  lastTouchMs = millis();
}

void drawAchievements() {
  screen = SCR_ACH;
  stageBlocked = true;
  selectTft();
  tft.fillRect(0, STAGE_Y, SCR_W, 188, C_BG);
  tft.drawRect(2, STAGE_Y + 2, SCR_W - 4, 184, C_GOLD);
  uint8_t got = 0;
  for (int i = 0; i < BADGE_COUNT; i++) if (pet.achMask & (1U << i)) got++;
  uint8_t totalPages = (BADGE_COUNT + 5) / 6;
  tft.setTextSize(1); tft.setTextColor(C_GOLD);
  tft.setCursor(10, STAGE_Y + 7);
  tft.printf("BADGES  %u/%u  (p%u/%u)", got, BADGE_COUNT, achPage + 1, totalPages);

  uint8_t start = achPage * 6;
  for (int i = 0; i < 6; i++) {
    uint8_t id = start + i;
    if (id >= BADGE_COUNT) break;
    int16_t col = i % 2, row = i / 2;
    int16_t bx = 8 + col * 114, by = STAGE_Y + 21 + row * 44;
    bool has = (pet.achMask & (1U << id)) != 0;
    tft.fillRoundRect(bx, by, 108, 41, 5, has ? C_BTN_HI : C_BOX);
    tft.drawRoundRect(bx, by, 108, 41, 5, has ? C_GOLD : 0x39E7);
    if (has) drawBadge(id, bx + 2, by + 1);
    else { tft.drawRect(bx + 4, by + 3, 35, 35, 0x39E7); tft.setTextColor(0x528A); tft.setCursor(bx + 18, by + 16); tft.print("?"); }
    tft.setTextSize(1); tft.setTextColor(has ? C_TEXT : 0x630C);
    tft.setCursor(bx + 44, by + 16);
    char nm[11]; strncpy(nm, BADGE_NAMES[id], 10); nm[10] = '\0';
    tft.print(nm);
  }
  const char* lbl[3] = { "PREV", "NEXT", "BACK" };
  uint16_t col[3] = { C_MUTED, C_GOLD, C_PINK };
  for (int i = 0; i < 3; i++) {
    int16_t bx = 8 + i * 76;
    tft.fillRoundRect(bx, STAGE_Y + 155, 72, 28, 6, C_BOX);
    tft.drawRoundRect(bx, STAGE_Y + 155, 72, 28, 6, col[i]);
    tft.setTextColor(col[i]); tft.setCursor(bx + 24, STAGE_Y + 165); tft.print(lbl[i]);
  }
  setDialog("Tap any badge to see how to unlock!");
  lastTouchMs = millis();
}

// ===================== MINI-GAMES & DIALOGS ==================
void drawGlassGraphic(int16_t cx, int16_t baseY, uint8_t num, bool hl, bool safeM, bool badM) {
  uint16_t out = hl ? C_GOLD : C_HI;
  uint16_t liq = badM ? C_RED : (safeM ? C_CYAN : C_PINK);
  tft.setTextSize(2);
  tft.setTextColor(safeM ? C_GREEN : (badM ? C_RED : C_TEXT));
  tft.setCursor(cx - 5, baseY - 74);
  tft.print(safeM ? "O" : (badM ? "X" : "?"));
  tft.fillRect(cx - 18, baseY - 46, 36, 44, C_BOX);
  tft.fillRect(cx - 16, baseY - 28, 32, 24, liq);
  tft.fillRect(cx - 16, baseY - 28, 32, 4, C_HI);
  tft.drawRect(cx - 18, baseY - 46, 36, 44, out);
  tft.drawFastHLine(cx - 19, baseY - 2, 38, C_TEXT);
  tft.drawFastVLine(cx - 13, baseY - 42, 32, C_TEXT);
  tft.setTextSize(1); tft.setTextColor(C_TEXT);
  tft.setCursor(cx - 3, baseY + 6); tft.printf("%d", num);
}

void playSpecialTimeSequence() {
  stageBlocked = true;
  triggerLedCelebration(14500);
  const char* captions[4] = {
    "Come closer, Darling...",
    "Heh... you actually asked for it.",
    "Don't blink now...",
    "After what happened that night, she passed out on the couch.",
  };
  for (uint8_t i = 0; i < SPECIAL_COUNT; i++) {
    // 1.5s black intertitle panel right before the Couch scene (total 11.5s!)
    if (i == 3) {
      selectTft();
      tft.fillRect(0, STAGE_Y, SCR_W, 188, 0x0000);
      tft.drawRect(8, STAGE_Y + 8, SCR_W - 16, 172, 0x518A);
      tft.drawRect(11, STAGE_Y + 11, SCR_W - 22, 166, C_BORDER);
      tft.setTextSize(1); tft.setTextColor(C_PINK, 0x0000);
      tft.setCursor(93, STAGE_Y + 46); tft.print("*  *  *");
      tft.setTextSize(2); tft.setTextColor(C_HI, 0x0000);
      tft.setCursor(60, STAGE_Y + 74); tft.print("THAT NIGHT");
      tft.setTextSize(1); tft.setTextColor(C_MUTED, 0x0000);
      tft.setCursor(45, STAGE_Y + 112); tft.print("The scene is happening...");
      tft.setTextColor(C_PINK, 0x0000);
      tft.setCursor(93, STAGE_Y + 138); tft.print("*  *  *");

      setDialog("As the night goes on behind closed doors...");
      drawDialogFrame();
      uint32_t stMid = millis();
      while (millis() - stMid < 2200) {
        uint32_t now = millis();
        tickDialog(now);
        tickMoodLed(now);
        if (wifiConnected || apActive) server.handleClient();
        delay(6);
      }
    }

    uint32_t off = pgm_read_dword(&SPECIAL_OFFSETS[i]);
    uint32_t len = pgm_read_dword(&SPECIAL_LENGTHS[i]);
    decodeStageFlash(SPECIAL_DATA + off, len, false);
    setDialog(captions[i]);
    drawDialogFrame();
    uint32_t st = millis();
    uint32_t holdMs = (i == 3) ? 3300UL : 3000UL;  // 3x3.0s + 2.2s + 3.3s = 14.5s total!
    while (millis() - st < holdMs) {
      uint32_t now = millis();
      tickDialog(now);
      tickMoodLed(now);
      if (wifiConnected || apActive) server.handleClient();
      delay(6);
    }
  }
  stageBlocked = false;
  screen = SCR_HOME;
  pet.tipsy = 0;    // Next day: completely sober!
  pet.mood = 100;   // Next day: 100% happy!
  pet.energy = 100; // Next day: full energy again!
  pet.coins += 30;
  pet.sleeping = true;
  unlockBadge(14);
  addXp(50);
  lastInteractMs = millis();
  lastTouchMs = millis();
  drawStaticChrome();
  setDialog("Next day! 100% Mood & ENGY, 0% Tpsy");
  startClip(CLIP_SLEEP, false, 255, 255);
  saveState();
}

void openSpecialTimePrompt() {
  screen = SCR_SPECIAL_ASK;
  stageBlocked = false;
  if (isSpecialBoostActive()) setDialog("Tipsy & moody... Special? (1/2, 0E!)");
  else setDialog("Do you really want Special Time?");
  startClip(CLIP_DROOL, true, 255, 255);
  selectTft();
  tft.fillRect(0, BTN_Y - 2, SCR_W, SCR_H - (BTN_Y - 2), C_PANEL);
  tft.drawFastHLine(0, BTN_Y - 2, SCR_W, C_PINK);
  tft.fillRoundRect(4, BTN_Y, 112, 38, 7, C_BTN_HI);
  tft.drawRoundRect(4, BTN_Y, 112, 38, 7, C_GREEN);
  tft.setTextSize(1); tft.setTextColor(C_GREEN); tft.setCursor(44, BTN_Y + 15); tft.print("YES (1)");
  tft.fillRoundRect(124, BTN_Y, 112, 38, 7, C_BTN);
  tft.drawRoundRect(124, BTN_Y, 112, 38, 7, C_RED);
  tft.setTextColor(C_RED); tft.setCursor(166, BTN_Y + 15); tft.print("NO (3)");
  hudDirty = false;
  lastTouchMs = millis();
}

void answerSpecialTime(bool yes) {
  screen = SCR_HOME; stageBlocked = false;
  lastInteractMs = millis();
  if (!yes) {
    setDialog("Smart choice, Darling~");
    drawStaticChrome();
    startClip(CLIP_SMUG, true, 255, 255);
    return;
  }
  bool boosted = isSpecialBoostActive();
  if (!boosted) {
    if (pet.energy < 15) {
      setDialog("Too exhausted for that! Nap first.");
      drawStaticChrome();
      startClip(CLIP_SIGH, true, 255, 255);
      return;
    }
    pet.energy = (int16_t)constrain((int)pet.energy - 15, 0, 100);
  }
  uint32_t odds = boosted ? 2UL : 7UL;  // 1/2 when tipsy & low mood (energy ignored), else 1/7
  if ((esp_random() % odds) == 0) {
    playSpecialTimeSequence();
  } else {
    // Refusal: mood randomly goes UP or DOWN!
    bool moodUp = ((esp_random() % 2) == 0);
    int delta = moodUp ? (int)(4 + (esp_random() % 7)) : -(int)(4 + (esp_random() % 7));
    pet.mood = (int16_t)constrain((int)pet.mood + delta, 0, 100);
    const char* line = moodUp
      ? pickNonRepeat(SPECIAL_NO_UP_QUOTES, 3, lastSpecQ)
      : pickNonRepeat(SPECIAL_NO_DOWN_QUOTES, 3, lastSpecQ);
    setDialog(line);
    drawStaticChrome();
    if (moodUp) {
      uint8_t fl[2] = { CLIP_BLUSH, CLIP_SMUG };
      startClip(fl[esp_random() % 2], true, 255, 255);
    } else {
      uint8_t rej[2] = { CLIP_D_NO, CLIP_SIDEEYE };
      startClip(rej[esp_random() % 2], true, 255, 255);
    }
    hudDirty = true;
    markDirty();
  }
}

void startCupsGame() {
  if (pet.energy < 18) { screen = SCR_HOME; stageBlocked = false; drawStaticChrome(); setDialog("Too tired! H2O or Nap first."); startClip(CLIP_BORED_A, false, 255, 255); return; }
  pet.energy = (int16_t)constrain((int)pet.energy - 18, 0, 100);
  safeCup = (uint8_t)(esp_random() % 3);
  screen = SCR_CUPS; cupsPhase = CUPS_SHUFFLE; stageBlocked = false;
  setDialog("Pick a glass, land based creature!");
  startClip((esp_random() % 2 == 0) ? CLIP_SHUFFLE_A : CLIP_SHUFFLE_B, false, 255, 255);
  mgTimerMs = millis() + 1700;
  hudDirty = true; markDirty();
}

void drawCupsPicker(int8_t picked, bool reveal) {
  stageBlocked = true;
  drawBarStageBg();
  selectTft();
  tft.fillRect(14, STAGE_Y + 10, 212, 18, C_BOX);
  tft.drawRect(14, STAGE_Y + 10, 212, 18, C_HI);
  tft.setTextSize(1); tft.setTextColor(C_TEXT);
  tft.setCursor(38, STAGE_Y + 15);
  tft.print(reveal ? "REVEAL! SAFE = GREEN O" : "TAP / BTN 1, 2, OR 3!");
  for (int i = 0; i < 3; i++) {
    drawGlassGraphic(46 + i * 74, STAGE_Y + 162, i + 1, (i == picked), (reveal && i == safeCup), (reveal && i == picked && i != safeCup));
  }
}

void startCoinGame() {
  if (pet.energy < 12) { screen = SCR_HOME; stageBlocked = false; drawStaticChrome(); setDialog("No energy! H2O or Nap first."); startClip(CLIP_BORED_B, false, 255, 255); return; }
  pet.energy = (int16_t)constrain((int)pet.energy - 12, 0, 100);
  coinResult = (uint8_t)(esp_random() % 2);
  screen = SCR_COIN; coinPhase = COIN_TOSSING; stageBlocked = false;
  setDialog("Flipping coin! Heaven or Hell?");
  startClip(CLIP_D_COIN, false, 255, 255);
  hudDirty = true; markDirty();
}

void drawCoinChoice() {
  stageBlocked = true;
  drawBarStageBg();
  selectTft();
  tft.fillRect(22, STAGE_Y + 18, 196, 22, C_BOX);
  tft.drawRect(22, STAGE_Y + 18, 196, 22, C_GOLD);
  tft.setTextSize(1); tft.setTextColor(C_GOLD);
  tft.setCursor(52, STAGE_Y + 25); tft.print("CALL IT: HEAVEN / HELL");

  tft.fillRoundRect(16, STAGE_Y + 62, 96, 78, 10, C_BTN);
  tft.drawRoundRect(16, STAGE_Y + 62, 96, 78, 10, C_GOLD);
  tft.setTextColor(C_GOLD); tft.setCursor(46, STAGE_Y + 88); tft.print("HEADS");
  tft.setTextColor(C_MUTED); tft.setCursor(40, STAGE_Y + 108); tft.print("(BTN 1)");

  tft.fillRoundRect(128, STAGE_Y + 62, 96, 78, 10, C_BTN);
  tft.drawRoundRect(128, STAGE_Y + 62, 96, 78, 10, C_RED);
  tft.setTextColor(C_RED); tft.setCursor(161, STAGE_Y + 88); tft.print("TAILS");
  tft.setTextColor(C_MUTED); tft.setCursor(154, STAGE_Y + 108); tft.print("(BTN 3)");
}

void startRussianShotGame() {
  if (pet.energy < 15) { screen = SCR_HOME; stageBlocked = false; drawStaticChrome(); setDialog("Too drained for roulette!"); startClip(CLIP_SIGH, true, 255, 255); return; }
  pet.energy = (int16_t)constrain((int)pet.energy - 15, 0, 100);
  screen = SCR_HOME; stageBlocked = false;
  drawStaticChrome();
  bool hit = ((esp_random() % 6) == 0);
  if (hit) {
    pet.mood = (int16_t)constrain((int)pet.mood - 12, 0, 100);
    pet.drinks++;
    if (!checkAndTriggerPukeMilestone(false)) {
      pet.tipsy = (int16_t)constrain((int)pet.tipsy + applyTipsyGain(15), 0, 100);
      applyTipsyMoodRule();
      setDialog("BANG!! Forced Hellspirytus!!");
      startClip(CLIP_D_GUN, false, CLIP_D_BLOOD, CLIP_DRINK_C2);
    }
  } else {
    pet.coins += 30;
    pet.mood = (int16_t)constrain((int)pet.mood + 14, 0, 100);
    unlockBadge(8);
    addXp(35);
    setDialog("Click... safe! +30c, Darling!");
    startClip(CLIP_D_GUN, false, CLIP_CHEERS_C2, CLIP_VICTORY);
  }
  hudDirty = true; markDirty();
}

// ===================== SHOT BLASTER (TEAR-FREE FB ARCADE!) ===
void spawnShSparks(int16_t x, int16_t y, uint16_t col, uint8_t count) {
  for (uint8_t k = 0; k < count; k++) {
    for (int i = 0; i < 14; i++) {
      if (shSparks[i].life == 0) {
        shSparks[i] = {
          x, y,
          (int8_t)((int)(esp_random() % 7) - 3),
          (int8_t)((int)(esp_random() % 7) - 3),
          (uint8_t)(6 + (esp_random() % 5)),
          col
        };
        break;
      }
    }
  }
}

void fbBlitBossSprite(int16_t x, int16_t y, bool flash) {
  uint16_t whiteBE = be16(C_TEXT);
  for (uint16_t cy = 0; cy < BOSS_SZ; cy++) {
    int16_t dy = y + (int16_t)cy;
    if ((uint16_t)dy >= STAGE_H) continue;
    uint16_t* row = stageFb + dy * STAGE_W;
    for (uint16_t cx = 0; cx < BOSS_SZ; cx++) {
      int16_t dx = x + (int16_t)cx;
      if ((uint16_t)dx >= STAGE_W) continue;
      uint16_t c = pgm_read_word(&BOSS_SPRITE[cy * BOSS_SZ + cx]);
      if (c != BOSS_KEY) row[dx] = flash ? whiteBE : be16(c);
    }
  }
}

void drawShooterButtons() {
  selectTft();
  tft.fillRect(0, BTN_Y - 2, SCR_W, SCR_H - (BTN_Y - 2), C_PANEL);
  tft.drawFastHLine(0, BTN_Y - 2, SCR_W, 0x4128);
  const char* lbl[4] = { "< LEFT", "FIRE", "RIGHT >", "EXIT" };
  uint16_t col[4] = { C_CYAN, C_PINK, C_CYAN, C_MUTED };
  for (int i = 0; i < 4; i++) {
    const BtnRect& b = HOME_BTNS[i];
    tft.fillRoundRect(b.x, b.y, b.w, b.h, 7, i == 1 ? C_BTN_HI : C_BTN);
    tft.drawRoundRect(b.x, b.y, b.w, b.h, 7, col[i]);
    int16_t tw = (int16_t)strlen(lbl[i]) * 6;
    tft.setTextSize(1); tft.setTextColor(i == 1 ? C_HI : C_TEXT);
    tft.setCursor(b.x + (b.w - tw) / 2, b.y + (b.h - 8) / 2); tft.print(lbl[i]);
  }
}

void firePlayerBolt(uint32_t now) {
  if (now < shFireCdMs) return;
  for (int i = 0; i < 6; i++) {
    if (!shBullets[i].active) {
      shBullets[i] = { shPx, (int16_t)164, true };
      shFireCdMs = now + 175;
      break;
    }
  }
}

void renderShooterFrame(uint32_t now) {
  if (!fbActive) {
    // Minimal fallback if PSRAM unavailable
    selectTft();
    tft.fillRect(0, STAGE_Y, SCR_W, 188, C_BG);
    tft.fillTriangle(shPx, STAGE_Y + 170, shPx - 10, STAGE_Y + 182, shPx + 10, STAGE_Y + 182, C_CYAN);
    tft.fillRect(shBossX, STAGE_Y + 22, BOSS_SZ, BOSS_SZ, shBossFlash ? C_TEXT : C_PINK);
    return;
  }

  fbClear(shHitFlash > 0 ? 0x3004 : C_BG);

  // Subtle parallax twinkling starfield (never erased!)
  uint16_t sc1 = be16(C_PINK), sc2 = be16(0x518A), sc3 = be16(C_TEXT);
  for (int i = 0; i < 26; i++) {
    int16_t sx = (i * 53 + 17) % SCR_W;
    int16_t sy = 16 + (int16_t)(((uint32_t)(i * 37) + (now / (i % 2 == 0 ? 90UL : 160UL))) % 166UL);
    fbPixel(sx, sy, (i % 5 == 0) ? sc3 : ((i % 3 == 0) ? sc1 : sc2));
  }

  // Ground line
  fbFillRect(0, 185, STAGE_W, 2, C_CYAN);

  // Boss HP bar + lives HUD inside framebuffer
  fbDrawText(6, 5, "BOSS", C_PINK);
  fbDrawRect(36, 5, 112, 8, C_BORDER);
  int16_t fw = (int16_t)(110 * constrain((int)shBossHp, 0, 14) / 14);
  if (fw > 0) fbFillRect(37, 6, fw, 6, shBossHp <= 5 ? C_RED : C_PINK);
  char hpBuf[12];
  snprintf(hpBuf, sizeof(hpBuf), "HP:%d/3", shLives);
  fbDrawText(186, 5, hpBuf, shLives <= 1 ? C_RED : C_AMBER);

  // Boss sprite (40x40 crisp blit, zero flicker!)
  fbBlitBossSprite(shBossX, 22, shBossFlash > 0);
  if (shBossFlash > 0) shBossFlash--;
  if (shHitFlash > 0) shHitFlash--;

  // Player cannon + exhaust flicker
  fbDrawTriangleFilled(shPx, 169, shPx - 10, 182, shPx + 10, 182, shHitFlash ? C_RED : C_CYAN);
  fbFillRect(shPx - 2, 173, 4, 8, C_TEXT);
  if ((now / 70) & 1) fbFillRect(shPx - 2, 182, 4, 3, C_AMBER);

  // Bullets
  for (int i = 0; i < 6; i++) {
    if (!shBullets[i].active) continue;
    fbFillRect(shBullets[i].x - 2, shBullets[i].y, 4, 9, C_CYAN);
    fbFillRect(shBullets[i].x - 1, shBullets[i].y, 2, 4, C_TEXT);
  }

  // Falling Hellspirytus shot glasses
  for (int i = 0; i < 7; i++) {
    if (!shDrops[i].active) continue;
    fbFillRect(shDrops[i].x - 4, shDrops[i].y, 8, 10, C_PINK);
    fbFillRect(shDrops[i].x - 3, shDrops[i].y + 1, 6, 2, C_TEXT);
    fbDrawRect(shDrops[i].x - 4, shDrops[i].y, 8, 10, C_HI);
  }

  // Sparks / explosions
  for (int i = 0; i < 14; i++) {
    if (shSparks[i].life == 0) continue;
    fbFillRect(shSparks[i].x, shSparks[i].y, 2, 2, shSparks[i].col);
  }

  flushStageFb();
}

void startShotBlaster() {
  if (pet.energy < 20) {
    screen = SCR_HOME; stageBlocked = false; drawStaticChrome();
    setDialog("Need 20 ENGY! H2O or Nap first.");
    startClip(CLIP_BORED_A, false, 255, 255);
    return;
  }
  pet.energy = (int16_t)constrain((int)pet.energy - 20, 0, 100);
  screen = SCR_SHOOTER; stageBlocked = true;
  shPx = 120; shBossX = 100; shBossDir = 1;
  shBossHp = 14; shLives = 3; shBossFlash = 0; shHitFlash = 0;
  shTouchDir = 0; shTouchFire = false;
  for (int i = 0; i < 6; i++) shBullets[i].active = false;
  for (int i = 0; i < 7; i++) shDrops[i].active = false;
  for (int i = 0; i < 14; i++) shSparks[i].life = 0;
  uint32_t now = millis();
  shStartMs = now; shTickMs = now; shBossShotMs = now + 650; shFireCdMs = 0;
  drawShooterButtons();
  setDialog("Drag stage or hold arrows! Auto-fire!");
  hudDirty = false; markDirty();
  renderShooterFrame(now);
}

void tickShotBlaster(uint32_t now) {
  if (now - shTickMs < 33) return;  // ~30 FPS butter-smooth!
  shTickMs = now;

  // Instant 1:1 touch steering (drag directly on stage OR hold bottom arrows!)
  int16_t tx = 0, ty = 0;
  bool touched = readScreenTouch(tx, ty);
  bool btnL = (digitalRead(BTN_1) == LOW);
  bool btnR = (digitalRead(BTN_3) == LOW);
  bool btnF = (digitalRead(BTN_2) == LOW);

  if (touched) {
    if (ty >= BTN_Y - 6) {
      if (tx >= 180) {
        screen = SCR_HOME; stageBlocked = false; drawStaticChrome();
        startClip(pickAmbientClip(), false, 255, 255);
        lastTouchMs = now;
        return;
      } else if (tx < 61)  { shPx = (int16_t)max(14, (int)shPx - 7); firePlayerBolt(now); }
      else if (tx < 120)   { firePlayerBolt(now); }
      else                 { shPx = (int16_t)min(SCR_W - 14, (int)shPx + 7); firePlayerBolt(now); }
    } else if (ty >= STAGE_Y && ty < BOX_Y) {
      // Smooth 1:1 finger drag anywhere on stage with auto-fire!
      int16_t target = (int16_t)constrain((int)tx, 14, SCR_W - 14);
      shPx += (int16_t)constrain((int)(target - shPx), -14, 14);
      firePlayerBolt(now);
    }
  } else {
    if (btnL) shPx = (int16_t)max(14, (int)shPx - 7);
    if (btnR) shPx = (int16_t)min(SCR_W - 14, (int)shPx + 7);
    if (btnF) firePlayerBolt(now);
  }

  // Move boss
  int8_t spd = (shBossHp <= 6) ? 4 : 3;
  shBossX += (shBossDir > 0) ? spd : -spd;
  if (shBossX <= 6) { shBossX = 6; shBossDir = 1; }
  if (shBossX >= SCR_W - BOSS_SZ - 6) { shBossX = SCR_W - BOSS_SZ - 6; shBossDir = -1; }

  // Spawn falling shots
  uint32_t gap = (shBossHp <= 6) ? 520UL : 760UL;
  if (now >= shBossShotMs) {
    shBossShotMs = now + gap;
    for (int i = 0; i < 7; i++) {
      if (!shDrops[i].active) {
        shDrops[i] = { (int16_t)(shBossX + BOSS_SZ / 2), (int16_t)62, true };
        break;
      }
    }
  }

  // Update bullets
  for (int i = 0; i < 6; i++) {
    if (!shBullets[i].active) continue;
    shBullets[i].y -= 9;
    if (shBullets[i].y < 14) { shBullets[i].active = false; continue; }
    if (shBullets[i].x >= shBossX && shBullets[i].x <= shBossX + BOSS_SZ &&
        shBullets[i].y <= 22 + BOSS_SZ && shBullets[i].y >= 20) {
      shBullets[i].active = false;
      shBossHp--; shBossFlash = 2;
      spawnShSparks(shBullets[i].x, shBullets[i].y, C_CYAN, 5);
    }
  }

  // Update falling shots
  for (int i = 0; i < 7; i++) {
    if (!shDrops[i].active) continue;
    shDrops[i].y += (shBossHp <= 6) ? 5 : 4;
    if (shDrops[i].y > 178) { shDrops[i].active = false; continue; }
    if (abs(shDrops[i].x - shPx) < 12 && shDrops[i].y + 10 >= 170) {
      shDrops[i].active = false;
      shLives--; shHitFlash = 3;
      spawnShSparks(shPx, 174, C_RED, 6);
    }
  }

  // Update sparks
  for (int i = 0; i < 14; i++) {
    if (shSparks[i].life == 0) continue;
    shSparks[i].x += shSparks[i].vx;
    shSparks[i].y += shSparks[i].vy;
    shSparks[i].life--;
  }

  if (shBossHp <= 0) {
    uint32_t clearMs = now - shStartMs;
    pet.shWins++;
    if (pet.shBestMs == 0 || clearMs < pet.shBestMs) pet.shBestMs = clearMs;
    screen = SCR_HOME; stageBlocked = false;
    pet.coins += 40; pet.mood = (int16_t)constrain((int)pet.mood + 16, 0, 100);
    unlockBadge(12);
    addXp(45);
    triggerLedCelebration(1500);
    char wm[68];
    snprintf(wm, sizeof(wm), "CLEARED in %lu.%lus! +40c, Darling!", (unsigned long)(clearMs / 1000), (unsigned long)((clearMs % 1000) / 100));
    setDialog(wm);
    drawStaticChrome();
    startClip(CLIP_VICTORY, false, CLIP_D_CHEERS, 255);
    saveState();
    lastTouchMs = now;
    return;
  }
  if (shLives <= 0) {
    screen = SCR_HOME; stageBlocked = false;
    pet.drinks++;
    drawStaticChrome();
    if (!checkAndTriggerPukeMilestone(false)) {
      pet.tipsy = (int16_t)constrain((int)pet.tipsy + applyTipsyGain(16), 0, 100);
      applyTipsyMoodRule();
      setDialog("Out of candles, land creature~");
      startClip(CLIP_SMUG, true, CLIP_D_DRINK, 255);
    }
    saveState();
    lastTouchMs = now;
    return;
  }

  renderShooterFrame(now);
}

void openAskDialog() {
  screen = SCR_ASK;
  stageBlocked = false;
  setDialog(pickNonRepeat(ASK_QUESTIONS, 8, lastAskQ));
  startClip(CLIP_PROPOSE, false, 255, 255);
  selectTft();
  tft.fillRect(0, BTN_Y - 2, SCR_W, SCR_H - (BTN_Y - 2), C_PANEL);
  tft.drawFastHLine(0, BTN_Y - 2, SCR_W, C_HI);
  tft.fillRoundRect(4, BTN_Y, 112, 38, 7, C_BTN_HI);
  tft.drawRoundRect(4, BTN_Y, 112, 38, 7, C_GREEN);
  tft.setTextSize(1); tft.setTextColor(C_GREEN); tft.setCursor(44, BTN_Y + 15); tft.print("YES (1)");
  tft.fillRoundRect(124, BTN_Y, 112, 38, 7, C_BTN);
  tft.drawRoundRect(124, BTN_Y, 112, 38, 7, C_RED);
  tft.setTextColor(C_RED); tft.setCursor(166, BTN_Y + 15); tft.print("NO (3)");
  hudDirty = false;
  lastTouchMs = millis();
}

void answerAsk(bool yes) {
  screen = SCR_HOME; stageBlocked = false;
  scheduleAutoSleep(millis());
  pet.chats++;
  if (pet.chats >= 5) unlockBadge(13);
  if (yes) {
    bool wasFurious = (pet.mood < 30);
    pet.mood = (int16_t)constrain((int)pet.mood + (wasFurious ? 24 : 16), 0, 100);
    unlockBadge(7);
    addXp(22);
    if (wasFurious) {
      setDialog("Hmph... fine, I forgive you~");
      startClip(CLIP_D_YES, false, CLIP_SHOCK, CLIP_ACCEPT);
    } else {
      setDialog("YES!! Together forever, Darling!");
      startClip(CLIP_D_YES, false, CLIP_PROPOSE, CLIP_ACCEPT);
    }
  } else {
    pet.mood = (int16_t)constrain((int)pet.mood - 16, 0, 100);
    if (pet.mood < 30) {
      // Very angry (0-29%): stress drains energy & flips to fiery Yandere glare!
      pet.energy = (int16_t)constrain((int)pet.energy - 4, 0, 100);
      setDialog(pickNonRepeat(NO_QUOTES, 4, lastNoQ));
      startClip(CLIP_D_LIGHTER, false, CLIP_STARE_RED, CLIP_YANDERE);
    } else if (pet.mood < 70) {
      // Annoyed (30-69%): cold side-eye
      setDialog(pickNonRepeat(NO_QUOTES, 4, lastNoQ));
      startClip(CLIP_D_NO, false, CLIP_SIDEEYE, 255);
    } else {
      setDialog(pickNonRepeat(NO_QUOTES, 4, lastNoQ));
      startClip(CLIP_D_NO, false, CLIP_SIGH, 255);
    }
  }
  hudDirty = true; saveState();
}

// ===================== WI-FI (HOTSPOT + AP-SAFE SCAN + KB) ===
void drawApInfo() {
  screen = SCR_AP_INFO;
  stageBlocked = true;
  selectTft();
  tft.fillRect(0, STAGE_Y, SCR_W, 188, C_BG);
  tft.drawRect(2, STAGE_Y + 2, SCR_W - 4, 184, C_GREEN);
  tft.setTextSize(1);
  tft.setTextColor(C_GREEN); tft.setCursor(20, STAGE_Y + 16); tft.print("PHONE WI-FI HOTSPOT ACTIVE!");
  tft.setTextColor(C_TEXT);
  tft.setCursor(16, STAGE_Y + 42); tft.print("1. On your phone, join Wi-Fi:");
  tft.setTextColor(C_GOLD);
  tft.setCursor(24, STAGE_Y + 60); tft.print("FemmeSoule-Setup  (open)");
  tft.setTextColor(C_TEXT);
  tft.setCursor(16, STAGE_Y + 84); tft.print("2. Open in browser:");
  tft.setTextColor(C_CYAN);
  tft.setCursor(24, STAGE_Y + 102); tft.print("http://192.168.4.1/setup");
  tft.setTextColor(C_MUTED);
  tft.setCursor(16, STAGE_Y + 126); tft.print("Pick home Wi-Fi & save!");

  tft.fillRoundRect(36, STAGE_Y + 150, 168, 30, 7, C_BTN);
  tft.drawRoundRect(36, STAGE_Y + 150, 168, 30, 7, C_PINK);
  tft.setTextColor(C_TEXT); tft.setCursor(102, STAGE_Y + 161); tft.print("CANCEL");
  setDialog("Connect phone to FemmeSoule-Setup!");
  lastTouchMs = millis();
}

void startSetupHotspot() {
  WiFi.mode(WIFI_AP_STA);
  WiFi.setSleep(false);
  WiFi.softAP("FemmeSoule-Setup");
  apActive = true;
  if (!webStarted) { setupWebServer(); webStarted = true; }
  Serial.println("Setup Hotspot ON: SSID=FemmeSoule-Setup  URL=http://192.168.4.1/setup");
  drawApInfo();
}

void stopSetupHotspot() {
  WiFi.softAPdisconnect(true);
  apActive = false;
}

void drawWifiList() {
  screen = SCR_WIFI_LIST;
  stageBlocked = true;
  selectTft();
  tft.fillRect(0, STAGE_Y, SCR_W, 188, C_BG);
  tft.drawRect(2, STAGE_Y + 2, SCR_W - 4, 184, C_GREEN);
  uint8_t totalPages = (wifiNetCount == 0) ? 1 : (uint8_t)((wifiNetCount + WIFI_PER_PAGE - 1) / WIFI_PER_PAGE);
  if (wifiPage >= totalPages) wifiPage = totalPages - 1;
  uint8_t start = wifiPage * WIFI_PER_PAGE;
  uint8_t onPage = (wifiNetCount > start) ? (uint8_t)min((int)(wifiNetCount - start), (int)WIFI_PER_PAGE) : 0;
  if (onPage > 0 && menuCursor >= onPage) menuCursor = onPage - 1;

  tft.setTextSize(1); tft.setTextColor(C_GREEN);
  tft.setCursor(10, STAGE_Y + 7);
  tft.printf("WI-FI (%u)  p%u/%u", wifiNetCount, wifiPage + 1, totalPages);

  if (wifiNetCount == 0) {
    tft.setTextColor(C_RED); tft.setCursor(22, STAGE_Y + 62); tft.print("0 networks found!");
    tft.setTextColor(C_MUTED); tft.setCursor(18, STAGE_Y + 84); tft.print("Try HOTSPOT in Settings!");
  } else {
    for (uint8_t r = 0; r < onPage; r++) {
      uint8_t idx = start + r;
      int16_t ry = STAGE_Y + 20 + r * 33;
      bool sel = (r == menuCursor);
      tft.fillRoundRect(6, ry, 228, 30, 5, sel ? C_BTN_HI : C_BTN);
      tft.drawRoundRect(6, ry, 228, 30, 5, sel ? C_TEXT : (wifiNets[idx].open ? C_CYAN : C_BORDER));
      tft.setTextColor(C_TEXT); tft.setCursor(12, ry + 11);
      char s[21]; strncpy(s, wifiNets[idx].ssid, 20); s[20] = '\0';
      tft.print(s);
      tft.setTextColor(wifiNets[idx].rssi > -65 ? C_GREEN : C_AMBER);
      tft.setCursor(172, ry + 11); tft.printf("%ld", (long)wifiNets[idx].rssi);
      tft.setTextColor(wifiNets[idx].open ? C_CYAN : C_PINK);
      tft.setCursor(202, ry + 11); tft.print(wifiNets[idx].open ? "OPN" : "LCK");
    }
  }
  const char* fl[4] = { "PREV", "SCAN", "NEXT", "BACK" };
  uint16_t fc[4] = { C_MUTED, C_GREEN, C_MUTED, C_PINK };
  for (int i = 0; i < 4; i++) {
    int16_t bx = 6 + i * 58;
    tft.fillRoundRect(bx, STAGE_Y + 155, 54, 28, 5, C_BOX);
    tft.drawRoundRect(bx, STAGE_Y + 155, 54, 28, 5, fc[i]);
    tft.setTextColor(fc[i]); tft.setCursor(bx + 15, STAGE_Y + 165); tft.print(fl[i]);
  }
  setDialog("Tap a Wi-Fi or swipe PREV/NEXT!");
  lastTouchMs = millis();
}

int doWifiScanSync() {
  Serial.println("Starting Wi-Fi scan (2.4+5GHz)...");
  // Preserve active phone setup AP if running!
  WiFi.mode(apActive ? WIFI_AP_STA : WIFI_STA);
  WiFi.setSleep(false);
  if (!apActive) WiFi.disconnect(false, false);
  delay(180);
  WiFi.scanDelete();
  int n = WiFi.scanNetworks(false, false, false, 180);
  if (n <= 0) {
    delay(250);
    WiFi.scanDelete();
    n = WiFi.scanNetworks(false, false, false, 220);
  }
  Serial.printf("Wi-Fi scan result: %d\n", n);
  wifiNetCount = 0;
  if (n > 0) {
    for (int i = 0; i < n; i++) {
      String ss = WiFi.SSID(i);
      if (ss.length() == 0) continue;
      int32_t rssi = WiFi.RSSI(i);
      bool open = (WiFi.encryptionType(i) == WIFI_AUTH_OPEN);
      bool dup = false;
      for (uint8_t k = 0; k < wifiNetCount; k++) {
        if (ss.equals(wifiNets[k].ssid)) {
          if (rssi > wifiNets[k].rssi) { wifiNets[k].rssi = rssi; wifiNets[k].open = open; }
          dup = true; break;
        }
      }
      if (!dup && wifiNetCount < MAX_WIFI_NETS) {
        strncpy(wifiNets[wifiNetCount].ssid, ss.c_str(), 32);
        wifiNets[wifiNetCount].ssid[32] = '\0';
        wifiNets[wifiNetCount].rssi = rssi;
        wifiNets[wifiNetCount].open = open;
        wifiNetCount++;
      }
    }
    WiFi.scanDelete();
    for (uint8_t i = 1; i < wifiNetCount; i++) {
      WifiNet tmp = wifiNets[i]; int j = i - 1;
      while (j >= 0 && wifiNets[j].rssi < tmp.rssi) { wifiNets[j + 1] = wifiNets[j]; j--; }
      wifiNets[j + 1] = tmp;
    }
  }
  return wifiNetCount;
}

void scanWifiWithLoading() {
  showLoadingScreen(520, "Scanning 2.4 & 5 GHz Wi-Fi...");
  doWifiScanSync();
  wifiPage = 0;
  menuCursor = 0;
  drawWifiList();
}

static const char* const KB_ROWS[3][4] = {
  { "1234567890", "qwertyuiop", "asdfghjkl_", "zxcvbnm.-@" },
  { "1234567890", "QWERTYUIOP", "ASDFGHJKL_", "ZXCVBNM.-@" },
  { "!@#$%^&*()", "-_=+[]{}|/", ";:'\",.<>?\\", "~`#@$%&*+_" },
};

void drawKbPasswordField() {
  selectTft();
  tft.fillRect(6, 26, 228, 28, C_BOX);
  tft.drawRect(6, 26, 228, 28, C_CYAN);
  char disp[35];
  size_t len = strlen(kbPass);
  size_t s0 = (len > 31) ? (len - 31) : 0;
  size_t out = 0;
  for (size_t i = s0; i < len && out < 32; i++) disp[out++] = kbShow ? kbPass[i] : '*';
  disp[out] = '\0';
  tft.setTextSize(1); tft.setTextColor(C_TEXT, C_BOX);
  tft.setCursor(12, 36); tft.print(disp); tft.print("_");
}

void drawWifiKeyboard(const char* err) {
  screen = SCR_WIFI_KB;
  stageBlocked = true;
  selectTft();
  tft.fillScreen(C_BG);
  tft.fillRect(0, 0, SCR_W, 24, C_PANEL);
  tft.setTextSize(1); tft.setTextColor(C_HI, C_PANEL); tft.setCursor(6, 8);
  char hs[25]; strncpy(hs, kbSsid, 24); hs[24] = '\0';
  tft.printf("PW: %s", hs);
  tft.fillRoundRect(178, 2, 58, 20, 4, C_BTN);
  tft.drawRoundRect(178, 2, 58, 20, 4, C_RED);
  tft.setTextColor(C_RED); tft.setCursor(189, 8); tft.print("CANCEL");
  drawKbPasswordField();
  if (err) { tft.setTextColor(C_RED); tft.setCursor(8, 56); tft.print(err); }
  for (int r = 0; r < 4; r++) {
    int16_t ky = 68 + r * 42;
    for (int c = 0; c < 10; c++) {
      int16_t kx = 1 + c * 24;
      tft.fillRoundRect(kx, ky, 22, 38, 4, C_BTN);
      tft.drawRoundRect(kx, ky, 22, 38, 4, 0x626C);
      tft.setTextColor(C_TEXT); tft.setCursor(kx + 8, ky + 15);
      tft.write((uint8_t)KB_ROWS[kbMode][r][c]);
    }
  }
  tft.fillRoundRect(4, 240, 60, 34, 6, C_BTN_HI); tft.drawRoundRect(4, 240, 60, 34, 6, C_PINK);
  tft.setTextColor(C_HI); tft.setCursor(16, 253); tft.print(kbMode == 0 ? "abc->A" : (kbMode == 1 ? "ABC->#" : "#+->a"));
  tft.fillRoundRect(68, 240, 96, 34, 6, C_BTN); tft.drawRoundRect(68, 240, 96, 34, 6, C_BORDER);
  tft.setTextColor(C_TEXT); tft.setCursor(101, 253); tft.print("SPACE");
  tft.fillRoundRect(168, 240, 68, 34, 6, C_BTN); tft.drawRoundRect(168, 240, 68, 34, 6, C_AMBER);
  tft.setTextColor(C_AMBER); tft.setCursor(192, 253); tft.print("DEL");

  tft.fillRoundRect(4, 280, 64, 34, 6, C_BOX); tft.drawRoundRect(4, 280, 64, 34, 6, C_CYAN);
  tft.setTextColor(C_CYAN); tft.setCursor(22, 293); tft.print(kbShow ? "HIDE" : "SHOW");
  tft.fillRoundRect(72, 280, 64, 34, 6, C_BOX); tft.drawRoundRect(72, 280, 64, 34, 6, C_MUTED);
  tft.setTextColor(C_MUTED); tft.setCursor(89, 293); tft.print("CLEAR");
  tft.fillRoundRect(140, 280, 96, 34, 6, C_BTN_HI); tft.drawRoundRect(140, 280, 96, 34, 6, C_GREEN);
  tft.setTextColor(C_GREEN); tft.setCursor(161, 293); tft.print("JOIN WIFI");
  lastTouchMs = millis();
}

void joinSelectedOpenWifi(const char* ssid) {
  bool ok = connectToNetwork(String(ssid), "", true);
  screen = SCR_HOME; stageBlocked = false; lastInteractMs = millis();
  if (ok) {
    char m[72]; snprintf(m, sizeof(m), "Joined! http://%s/", WiFi.localIP().toString().c_str());
    setDialog(m);
  } else {
    setDialog("Wi-Fi join failed! Retry?");
  }
  drawStaticChrome();
  startClip(ok ? CLIP_HAPPY : CLIP_SIGH, false, 255, 255);
}

// ===================== CHROME / HUD (CACHE-GATED!) ===========
void drawGearIcon(int16_t cx, int16_t cy, uint16_t col) {
  tft.drawCircle(cx, cy, 4, col);
  tft.drawPixel(cx, cy, col);
  tft.drawFastVLine(cx, cy - 6, 3, col);
  tft.drawFastVLine(cx, cy + 4, 3, col);
  tft.drawFastHLine(cx - 6, cy, 3, col);
  tft.drawFastHLine(cx + 4, cy, 3, col);
}

void drawTopBar(bool force) {
  uint8_t net = wifiConnected ? 2 : (apActive ? 1 : 0);
  uint8_t buff = (pet.liverCharges > 0 ? 1 : 0) | (pet.ownedUsagi ? 2 : 0);
  uint8_t isHome = (screen == SCR_HOME) ? 1 : 0;
  String tsStr = wifiConnected ? getTimeStr() : (apActive ? String("AP") : String("OFF"));

  if (!force &&
      pet.level == lastTopLv && pet.drinks == lastTopDr &&
      pet.coins == lastTopCo && pet.pukes == lastTopPk &&
      net == lastTopNet && buff == lastTopBuff && isHome == lastTopHome &&
      tsStr.equals(lastTopTime)) {
    return;
  }
  lastTopLv = pet.level; lastTopDr = pet.drinks;
  lastTopCo = pet.coins; lastTopPk = pet.pukes;
  lastTopNet = net; lastTopBuff = buff; lastTopHome = isHome;
  strncpy(lastTopTime, tsStr.c_str(), sizeof(lastTopTime) - 1);
  lastTopTime[sizeof(lastTopTime) - 1] = '\0';

  selectTft();
  tft.fillRect(0, 0, SCR_W, TOP_H, C_PANEL);
  tft.drawFastHLine(0, TOP_H - 1, SCR_W, C_BORDER);
  tft.setTextSize(1);

  int16_t cx = 3;
  char tok[16];
  tft.setTextColor(C_HI, C_PANEL);    snprintf(tok, sizeof(tok), "L%u ", pet.level);                  tft.setCursor(cx, 5); tft.print(tok); cx += (int16_t)strlen(tok) * 6;
  tft.setTextColor(C_AMBER, C_PANEL); snprintf(tok, sizeof(tok), "S%lu ", (unsigned long)pet.drinks); tft.setCursor(cx, 5); tft.print(tok); cx += (int16_t)strlen(tok) * 6;
  tft.setTextColor(C_GOLD, C_PANEL);  snprintf(tok, sizeof(tok), "C%lu ", (unsigned long)pet.coins);  tft.setCursor(cx, 5); tft.print(tok); cx += (int16_t)strlen(tok) * 6;
  tft.setTextColor(C_RED, C_PANEL);   snprintf(tok, sizeof(tok), "P%lu", (unsigned long)pet.pukes);   tft.setCursor(cx, 5); tft.print(tok);

  // Subtle buff dots (cyan = Demon Liver active, pink = Usagi Plush owned)
  if (pet.liverCharges > 0) tft.fillCircle(118, 8, 2, C_CYAN);
  if (pet.ownedUsagi)       tft.fillCircle(124, 8, 2, C_PINK);

  tft.fillCircle(132, 8, 3, wifiConnected ? C_GREEN : (apActive ? C_CYAN : C_AMBER));
  tft.setTextColor(C_MUTED, C_PANEL);
  tft.setCursor(138, 5);
  tft.print(lastTopTime);

  // Giant 68x32 Settings tab on HOME (top half here; lower half composited onto stageFb)
  if (isHome) {
    tft.fillRect(172, 0, 68, TOP_H, C_BTN_HI);
    tft.drawFastHLine(172, 0, 68, C_HI);
    tft.drawFastVLine(172, 0, TOP_H, C_HI);
    tft.drawFastVLine(239, 0, TOP_H, C_HI);
    drawGearIcon(188, 9, C_HI);
    tft.setTextColor(C_TEXT, C_BTN_HI);
    tft.setCursor(200, 5);
    tft.print("SET");
  } else {
    tft.fillRoundRect(174, 1, 64, 16, 4, C_BOX);
    tft.drawRoundRect(174, 1, 64, 16, 4, C_BORDER);
    tft.setTextColor(C_MUTED, C_BOX);
    tft.setCursor(184, 5);
    tft.print("SUBMENU");
  }
}

void drawNeonBar(int16_t y, const char* lbl, int16_t val, uint16_t col) {
  tft.setTextSize(1); tft.setTextColor(C_MUTED, C_PANEL);
  tft.setCursor(6, y); tft.print(lbl);
  int16_t bx = 44, by = y + 1, bw = 156, bh = 6;
  tft.drawRect(bx, by, bw, bh, 0x518A);
  int16_t fill = (int16_t)((bw - 2) * constrain((int)val, 0, 100) / 100);
  if (fill > 0) tft.fillRect(bx + 1, by + 1, fill, bh - 2, col);
  if (fill < bw - 2) tft.fillRect(bx + 1 + fill, by + 1, (bw - 2) - fill, bh - 2, C_BG);
  tft.setTextColor(col, C_PANEL); tft.setCursor(206, y); tft.printf("%3d%%", val);
}

void drawMeters(bool force) {
  if (!force && pet.mood == lastBarMood && pet.tipsy == lastBarTipsy && pet.energy == lastBarEnergy) return;
  selectTft();
  if (force) tft.fillRect(0, METER_Y, SCR_W, 32, C_PANEL);
  if (force || pet.mood != lastBarMood)     { drawNeonBar(METER_Y + 2,  "MOOD",  pet.mood,   C_PINK); lastBarMood = pet.mood; }
  if (force || pet.tipsy != lastBarTipsy)   { drawNeonBar(METER_Y + 12, "TIPSY", pet.tipsy,  pet.tipsy >= 85 ? C_RED : C_AMBER); lastBarTipsy = pet.tipsy; }
  if (force || pet.energy != lastBarEnergy) { drawNeonBar(METER_Y + 22, "ENGY",  pet.energy, pet.energy <= 20 ? C_RED : C_CYAN); lastBarEnergy = pet.energy; }
}

void drawHomeButtons(int8_t flashIdx) {
  selectTft();
  tft.fillRect(0, BTN_Y - 2, SCR_W, SCR_H - (BTN_Y - 2), C_PANEL);
  tft.drawFastHLine(0, BTN_Y - 2, SCR_W, 0x4128);
  for (int i = 0; i < 4; i++) {
    const BtnRect& b = HOME_BTNS[i];
    bool fl = (i == flashIdx);
    bool slp = (i == 3 && pet.sleeping);
    tft.fillRoundRect(b.x, b.y, b.w, b.h, 7, fl ? b.accent : (slp ? C_BTN_HI : C_BTN));
    tft.drawRoundRect(b.x, b.y, b.w, b.h, 7, fl ? C_TEXT : b.accent);
    const char* txt = slp ? "WAKE" : b.label;
    int16_t tw = (int16_t)strlen(txt) * 6;
    tft.setTextSize(1); tft.setTextColor(fl ? C_BG : C_TEXT);
    tft.setCursor(b.x + (b.w - tw) / 2, b.y + (b.h - 8) / 2); tft.print(txt);
  }
}

void drawStaticChrome() {
  drawTopBar(true);
  drawDialogFrame();
  drawMeters(true);
  drawHomeButtons(-1);
  hudDirty = false;
}

// ===================== WEB COMPANION + PHONE WI-FI SETUP =====
const char SETUP_HTML[] PROGMEM = R"rawliteral(<!doctype html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Femme Soule Wi-Fi Setup</title>
<style>
body{margin:0;background:#110616;color:#faeef6;font-family:system-ui,sans-serif;display:flex;justify-content:center;padding:20px}
.box{width:100%;max-width:380px;background:#1d0d26;border:1px solid #8a446f;border-radius:16px;padding:18px}
h1{margin:0 0 8px;color:#ffb4d9;font-size:1.2rem}
button,input,select{width:100%;padding:12px;margin:7px 0;border-radius:10px;border:1px solid #8a446f;background:#120816;color:#fff;font-size:1rem;box-sizing:border-box}
button{background:#4b1f4c;font-weight:700;cursor:pointer}
.ok{background:#184733;border-color:#4ade80}
p{font-size:.86rem;color:#d6b8cf}
</style></head><body><div class="box">
<h1>Femme Soule Wi-Fi Setup</h1>
<p>Pick your home Wi-Fi using your phone keyboard — no tiny screen typing!</p>
<button onclick="scan()">Scan Networks</button>
<select id="list"><option value="">-- tap Scan Networks --</option></select>
<input id="ssid" placeholder="Or type Wi-Fi name (SSID)">
<input id="pass" type="password" placeholder="Wi-Fi password">
<button class="ok" onclick="save()">Save &amp; Connect</button>
<p id="msg"></p>
</div><script>
async function scan(){
  const m=document.getElementById('msg'); m.textContent='Scanning 2.4 & 5 GHz...';
  try{
    const r=await (await fetch('/ap/scan')).json();
    const s=document.getElementById('list'); s.innerHTML='<option value="">-- choose Wi-Fi --</option>';
    r.forEach(n=>{const o=document.createElement('option');o.value=n.s;o.textContent=`${n.s} (${n.r} dBm)`;s.appendChild(o);});
    s.onchange=()=>{document.getElementById('ssid').value=s.value;};
    m.textContent=`Found ${r.length} network(s).`;
  }catch(e){m.textContent='Scan failed, tap Scan again.';}
}
async function save(){
  const ssid=document.getElementById('ssid').value.trim();
  const pass=document.getElementById('pass').value;
  if(!ssid){document.getElementById('msg').textContent='Enter or pick a Wi-Fi name!';return;}
  document.getElementById('msg').textContent='Saving & connecting... look at the TFT!';
  await fetch('/ap/save',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},
    body:'ssid='+encodeURIComponent(ssid)+'&pass='+encodeURIComponent(pass)});
}
scan();
</script></body></html>)rawliteral";

const char INDEX_HTML[] PROGMEM = R"rawliteral(<!doctype html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<meta name="color-scheme" content="dark">
<title>Femme Soule — Pandemonium Deluxe</title>
<style>
:root{color-scheme:dark}*{box-sizing:border-box}
body{margin:0;min-height:100vh;background:#100614;color:#faeef6;font-family:system-ui,-apple-system,sans-serif;display:flex;justify-content:center;padding:16px}
.wrap{width:100%;max-width:440px;background:#1c0c24;border:1px solid #8a446f;border-radius:18px;padding:14px;box-shadow:0 18px 42px #000a}
.top{display:flex;justify-content:space-between;align-items:center;gap:8px;margin-bottom:10px}
h1{margin:0;font-size:1.05rem;color:#ffb4d9}
.badge{font-size:.7rem;padding:3px 9px;border-radius:99px;background:#2a1534;border:1px solid #6f355c;color:#9df5c2;white-space:nowrap}
.stage{position:relative;width:100%;aspect-ratio:240/188;border-radius:12px;overflow:hidden;border:2px solid #9d4e7f;background:#0b0410;cursor:pointer}
.stage img{width:100%;height:100%;object-fit:contain;display:block}
.pill{position:absolute;top:8px;left:8px;font-size:.7rem;font-weight:700;padding:3px 8px;border-radius:99px;background:#120816cc;border:1px solid #b5588f;color:#ffd0e7}
.dlg{margin:10px 0;padding:9px 11px;border-radius:8px;background:#0d0512;border:2px solid #9d4e7f;font-family:ui-monospace,monospace;font-size:.82rem;min-height:2.8em;color:#fff0f8}
.bar{margin:6px 0;font-size:.8rem}.row{display:flex;justify-content:space-between;margin-bottom:2px;color:#d6b8cf}
.trk{height:8px;background:#0e0512;border-radius:99px;overflow:hidden;border:1px solid #4d2640}
.fill{height:100%;border-radius:99px;transition:width .3s ease}
.btns{display:grid;grid-template-columns:repeat(4,1fr);gap:6px;margin-top:10px}
button,input.srch{padding:9px 5px;border-radius:9px;border:1px solid #8a446f;background:#2d1638;color:#fff;font-weight:700;cursor:pointer;font-size:.76rem}
button:hover{background:#432054;border-color:#ff94c7}
input.srch{width:100%;font-weight:400;cursor:text;background:#120816;margin-top:8px}
.shop{display:grid;grid-template-columns:repeat(2,1fr);gap:6px;margin-top:8px}
.gal{display:grid;grid-template-columns:repeat(3,1fr);gap:5px;margin-top:7px;max-height:260px;overflow:auto}
.gal button{padding:6px 4px;font-size:.66rem;font-weight:600}
.gal button.active{background:#662a5c;border-color:#ffb4d9}
.foot{margin-top:10px;font-size:.71rem;color:#c29fb9;display:flex;justify-content:space-between;gap:8px;flex-wrap:wrap}
</style></head><body><div class="wrap">
<div class="top"><h1>Femme Soule</h1><span class="badge" id="lvl">Lv.1</span></div>
<div class="stage" id="stage"><img id="pic" src="/frame/0.jpg" alt="Femme Soule"><span class="pill" id="clipPill">Idle</span></div>
<div class="dlg" id="quote">...</div>
<div class="bar"><div class="row"><span>MOOD</span><span id="mVal">--</span></div><div class="trk"><div class="fill" id="mBar" style="background:#f472b6"></div></div></div>
<div class="bar"><div class="row"><span>TIPSY</span><span id="tVal">--</span></div><div class="trk"><div class="fill" id="tBar" style="background:#fbbf24"></div></div></div>
<div class="bar"><div class="row"><span>ENERGY</span><span id="eVal">--</span></div><div class="trk"><div class="fill" id="eBar" style="background:#38bdf8"></div></div></div>
<div class="btns">
  <button type="button" onclick="act('shot')">Shot</button>
  <button type="button" onclick="act('water')">H2O</button>
  <button type="button" onclick="act('kiss')">Kiss</button>
  <button type="button" onclick="act('pet')">Pat</button>
  <button type="button" onclick="act('ask')">YES/NO</button>
  <button type="button" onclick="act('special')">Special</button>
  <button type="button" onclick="act('nap')" id="slpBtn">Nap</button>
  <button type="button" onclick="if(confirm('Reset save data?'))act('reset')">Reset</button>
</div>
<details style="margin-top:10px"><summary style="cursor:pointer;font-size:.8rem;color:#ffd08a">Bar Shop</summary>
  <div class="shop">
    <button type="button" onclick="act('buy_0')">Water Chaser (10c)</button>
    <button type="button" onclick="act('buy_1')">Hellspirytus (15c)</button>
    <button type="button" onclick="act('buy_2')">Demon Liver (40c)</button>
    <button type="button" onclick="act('buy_3')">Usagi Plush (55c)</button>
  </div>
</details>
<details style="margin-top:9px"><summary style="cursor:pointer;font-size:.8rem;color:#e6a8ca" id="galSum">All Animations</summary>
  <input class="srch" id="galFilter" placeholder="Filter animations...">
  <div class="gal" id="gal"></div>
</details>
<div class="foot"><span id="stats"></span><span id="sys"></span></div>
</div><script>
const pic=document.getElementById('pic'),pre=new Set();
let clips=[],curSeq=-1,curClip=1,curStep=0,curDir=1,curOncePP=false,tId=null,built=false;
function preload(id){const m=clips[id];if(!m)return;for(let i=0;i<m.c;i++){const x=m.s+i;if(!pre.has(x)){const im=new Image();im.src='/frame/'+x+'.jpg';pre.add(x);}}}
function fDelay(){const m=clips[curClip];if(!m)return 100;if(curClip===1){if(curStep===0)return 650;if(curStep===5)return 105;if(curStep===6)return 90;}if((curClip===4||curClip===5)&&curStep===m.c-1)return 360;return m.ms;}
function show(){const m=clips[curClip];if(m)pic.src='/frame/'+(m.s+curStep)+'.jpg';}
function step(){const m=clips[curClip];if(!m||m.c<=1)return;let stop=false;
  if(m.m===0){if(curStep+1<m.c)curStep++;else stop=true;}
  else if(m.m===1){curStep=(curStep+1)%m.c;}
  else{const n=curStep+curDir;if(n>=m.c){curDir=-1;curStep=Math.max(0,m.c-2);}else if(n<0){if(curOncePP)stop=true;else{curDir=1;curStep=Math.min(1,m.c-1);}}else curStep=n;}
  if(!stop){show();tId=setTimeout(step,fDelay());}}
function startClipJS(id,op,seq){if(tId)clearTimeout(tId);curClip=id;curOncePP=op;curSeq=seq;curStep=0;curDir=1;preload(id);show();
  document.querySelectorAll('#gal button').forEach(b=>b.classList.toggle('active',Number(b.dataset.id)===id));tId=setTimeout(step,fDelay());}
document.getElementById('stage').addEventListener('click',()=>act('pet'));
document.getElementById('galFilter').addEventListener('input',e=>{
  const q=e.target.value.toLowerCase();
  document.querySelectorAll('#gal button').forEach(b=>{b.style.display=b.textContent.toLowerCase().includes(q)?'':'none';});
});
async function poll(){try{const s=await(await fetch('/api/state')).json();
  if(s.clips&&!built){clips=s.clips;document.getElementById('galSum').textContent=`All Animations (${clips.length})`;const g=document.getElementById('gal');
    clips.forEach((c,i)=>{const b=document.createElement('button');b.type='button';b.dataset.id=i;b.textContent=c.n;b.onclick=()=>fetch('/api/clip?id='+i,{method:'POST'}).then(()=>setTimeout(poll,80));g.appendChild(b);});built=true;}
  document.getElementById('lvl').textContent=`Lv.${s.level} ${s.title} · ${s.badges}/${s.badgeMax}`;
  document.getElementById('clipPill').textContent=s.clipName;
  document.getElementById('quote').textContent=s.quote;
  document.getElementById('mVal').textContent=s.mood+'%';document.getElementById('mBar').style.width=s.mood+'%';
  document.getElementById('tVal').textContent=s.tipsy+'%';document.getElementById('tBar').style.width=s.tipsy+'%';
  document.getElementById('eVal').textContent=s.energy+'%';document.getElementById('eBar').style.width=s.energy+'%';
  document.getElementById('slpBtn').textContent=s.sleeping?'Wake':'Nap';
  document.getElementById('stats').textContent=`S:${s.drinks} P:${s.pukes} C:${s.coins} Lvr:${s.liver} W:${s.wins}`;
  document.getElementById('sys').textContent=`${s.fps}fps · ${s.psramMB}MB · ${s.time}`;
  if(clips.length&&s.seq!==curSeq)startClipJS(s.clip,!!s.oncePP,s.seq);
}catch(e){}}
async function loopPoll(){await poll();setTimeout(loopPoll,1000);}
async function act(a){await fetch('/api/action?do='+encodeURIComponent(a),{method:'POST'});setTimeout(poll,90);}
loopPoll();
</script></body></html>)rawliteral";

bool connectToNetwork(const String& ssid, const String& pass, bool saveOnSuccess) {
  if (ssid.length() == 0) return false;
  stageBlocked = false;
  drawStaticChrome();
  char msg[84];
  snprintf(msg, sizeof(msg), "Connecting to %s...", ssid.c_str());
  setDialog(msg);
  drawDialogFrame();

  WiFi.mode(apActive ? WIFI_AP_STA : WIFI_STA);
  WiFi.setSleep(false);
  WiFi.setHostname(WIFI_HOSTNAME);
  if (!apActive) { WiFi.disconnect(false, false); delay(120); }
  if (pass.length() > 0) WiFi.begin(ssid.c_str(), pass.c_str());
  else WiFi.begin(ssid.c_str());

  const ClipMeta& m = CLIPS[CLIP_LOADING];
  uint16_t stepMs = scaleDelayBySpeed(m.frameMs);
  uint32_t st = millis(), lastF = 0;
  uint16_t idx = 0;
  while (WiFi.status() != WL_CONNECTED && millis() - st < 12000UL) {
    uint32_t now = millis();
    if (lastF == 0 || now - lastF >= stepMs) {
      lastF = now;
      drawFrame(m.start + idx, true);
      idx = (idx + 1) % m.count;
    }
    tickDialog(now);
    tickMoodLed(now);
    delay(4);
  }
  if (WiFi.status() == WL_CONNECTED) {
    wifiConnected = true;
    if (apActive) stopSetupHotspot();
    if (saveOnSuccess) saveWiFiCreds(ssid, pass);
    configTime(TZ_OFFSET_SEC, 0, "pool.ntp.org", "time.nist.gov");
    MDNS.end();
    if (MDNS.begin(WIFI_HOSTNAME)) MDNS.addService("http", "tcp", 80);
    if (!webStarted) { setupWebServer(); webStarted = true; }
    Serial.printf("CONNECTED! http://%s/  or  http://%s.local/\n", WiFi.localIP().toString().c_str(), WIFI_HOSTNAME);
    return true;
  }
  wifiConnected = false;
  Serial.printf("Wi-Fi FAILED (status=%d)\n", (int)WiFi.status());
  return false;
}

void setupWebServer() {
  server.on("/", HTTP_GET, []() {
    server.send_P(200, "text/html; charset=utf-8", apActive ? SETUP_HTML : INDEX_HTML);
  });
  server.on("/setup", HTTP_GET, []() {
    server.send_P(200, "text/html; charset=utf-8", SETUP_HTML);
  });
  server.on("/ap/scan", HTTP_GET, []() {
    int count = doWifiScanSync();
    String j = "[";
    for (int i = 0; i < count; i++) {
      if (i) j += ",";
      j += "{\"s\":\"" + jsonEscape(wifiNets[i].ssid) + "\",\"r\":" + String(wifiNets[i].rssi) + "}";
    }
    j += "]";
    server.send(200, "application/json", j);
  });
  server.on("/ap/save", HTTP_POST, []() {
    pendingSsid = server.arg("ssid");
    pendingPass = server.arg("pass");
    pendingWifiJoin = (pendingSsid.length() > 0);
    server.send(200, "text/plain", "connecting");
  });

  server.on("/api/state", HTTP_GET, []() {
    uint8_t got = 0;
    for (int i = 0; i < BADGE_COUNT; i++) if (pet.achMask & (1U << i)) got++;
    char fpsBuf[10], memBuf[10];
    snprintf(fpsBuf, sizeof(fpsBuf), "%.1f", currentFps);
    snprintf(memBuf, sizeof(memBuf), "%.2f", (float)ESP.getFreePsram() / 1048576.0f);
    String j; j.reserve(3000);
    j += "{\"clip\":" + String(anim.clipId) + ",";
    j += "\"clipName\":\"" + jsonEscape(CLIPS[anim.clipId].name) + "\",";
    j += "\"seq\":" + String(anim.clipSeq) + ",";
    j += "\"oncePP\":" + String(anim.oncePP ? "true" : "false") + ",";
    j += "\"quote\":\"" + jsonEscape(dlgFull) + "\",";
    j += "\"title\":\"" + jsonEscape(levelTitle()) + "\",";
    j += "\"mood\":" + String(pet.mood) + ",";
    j += "\"tipsy\":" + String(pet.tipsy) + ",";
    j += "\"energy\":" + String(pet.energy) + ",";
    j += "\"level\":" + String(pet.level) + ",";
    j += "\"drinks\":" + String(pet.drinks) + ",";
    j += "\"pukes\":" + String(pet.pukes) + ",";
    j += "\"coins\":" + String(pet.coins) + ",";
    j += "\"liver\":" + String(pet.liverCharges) + ",";
    j += "\"usagi\":" + String(pet.ownedUsagi ? "true" : "false") + ",";
    j += "\"wins\":" + String(pet.shWins) + ",";
    j += "\"badges\":" + String(got) + ",";
    j += "\"badgeMax\":" + String(BADGE_COUNT) + ",";
    j += "\"fps\":" + String(fpsBuf) + ",";
    j += "\"psramMB\":" + String(memBuf) + ",";
    j += "\"sleeping\":" + String(pet.sleeping ? "true" : "false") + ",";
    j += "\"time\":\"" + getTimeStr() + "\",";
    j += "\"clips\":[";
    for (int i = 0; i < CLIP_COUNT; i++) {
      if (i) j += ",";
      j += "{\"s\":" + String(CLIPS[i].start) + ",\"c\":" + String(CLIPS[i].count) +
           ",\"ms\":" + String(scaleDelayBySpeed(CLIPS[i].frameMs)) + ",\"m\":" + String(CLIPS[i].loopMode) +
           ",\"n\":\"" + jsonEscape(CLIPS[i].name) + "\"}";
    }
    j += "]}";
    server.send(200, "application/json", j);
  });

  server.on("/api/action", HTTP_POST, []() {
    String a = server.arg("do");
    server.send(200, "text/plain", "ok");
    performAction(a);
  });

  server.on("/api/clip", HTTP_POST, []() {
    int id = server.arg("id").toInt();
    if (id >= 0 && id < CLIP_COUNT) {
      screen = SCR_HOME; stageBlocked = false;
      pet.sleeping = (id == CLIP_SLEEP);
      lastInteractMs = millis();
      setDialog(CLIPS[id].name);
      startClip((uint8_t)id, (CLIPS[id].loopMode == 2 && id != CLIP_SLEEP), 255, 255);
      hudDirty = true;
    }
    server.send(200, "text/plain", "ok");
  });

  server.onNotFound([]() {
    String uri = server.uri();
    if (uri.startsWith("/frame/") && uri.endsWith(".jpg")) {
      int id = uri.substring(7, uri.length() - 4).toInt();
      if (id >= 0 && id < TOTAL_FRAMES) {
        uint32_t off = pgm_read_dword(&FRAME_OFFSETS[id]);
        uint32_t len = pgm_read_dword(&FRAME_LENGTHS[id]);
        server.sendHeader("Cache-Control", "max-age=604800, immutable");
        server.setContentLength(len);
        server.send(200, "image/jpeg", "");
        WiFiClient client = server.client();
        const uint8_t* ptr = ANIM_DATA + off;
        uint32_t sent = 0;
        while (sent < len) {
          size_t chunk = (size_t)min((uint32_t)4096, len - sent);
          client.write(ptr + sent, chunk);
          sent += chunk;
        }
        return;
      }
    }
    server.send(404, "text/plain", "Not found");
  });
  server.begin();
}

// ===================== SERIAL CLI ============================
void handleSerialLine(String line) {
  line.trim();
  if (line.length() == 0) return;
  if (line == "help") {
    Serial.println("Commands: wifi SSID PASS | scan | ap | cal | intro | ledtest | shot | water | kiss | ask | shop | stats | reset | info");
  } else if (line == "intro") {
    playBootIntro(); screen = SCR_HOME; stageBlocked = false; drawStaticChrome(); startClip(pickAmbientClip(), false, 255, 255);
  } else if (line == "ledtest") {
#ifdef RGB_BUILTIN
    const char* rgbDef = "defined";
#else
    const char* rgbDef = "undefined";
#endif
    Serial.printf("Testing WS2812 on pin %d (RGB_BUILTIN=%s)...\n", (int)LED_TARGET_PIN, rgbDef);
    writeRgbForce(80, 0, 0); delay(450);
    writeRgbForce(0, 80, 0); delay(450);
    writeRgbForce(0, 0, 80); delay(450);
    writeRgbForce(0, 0, 0);
    Serial.println("LED test done.");
  } else if (line == "scan") {
    doWifiScanSync();
  } else if (line == "ap") {
    startSetupHotspot();
  } else if (line == "cal") {
    runCalibration(); screen = SCR_HOME; drawStaticChrome(); startClip(pickAmbientClip(), false, 255, 255);
  } else if (line == "stats") {
    drawStatsScreen();
  } else if (line == "info") {
    Serial.printf("Lv.%u (%s) S=%lu P=%lu C=%lu Liver=%u Usagi=%u Wins=%u FPS=%.1f PSRAM=%luB WiFi=%d IP=%s\n",
      pet.level, levelTitle(), (unsigned long)pet.drinks, (unsigned long)pet.pukes,
      (unsigned long)pet.coins, pet.liverCharges, pet.ownedUsagi, pet.shWins,
      currentFps, (unsigned long)ESP.getFreePsram(), wifiConnected, WiFi.localIP().toString().c_str());
  } else if (line.startsWith("wifi ")) {
    int sp = line.indexOf(' ', 5);
    String ss = (sp > 0) ? line.substring(5, sp) : line.substring(5);
    String pw = (sp > 0) ? line.substring(sp + 1) : "";
    bool ok = connectToNetwork(ss, pw, true);
    screen = SCR_HOME; stageBlocked = false; drawStaticChrome();
    setDialog(ok ? "Serial Wi-Fi connected!" : "Serial Wi-Fi failed!");
    startClip(ok ? CLIP_HAPPY : CLIP_SIGH, false, 255, 255);
  } else {
    performAction(line);
  }
}

// ===================== PHYSICAL BUTTON HANDLER ===============
void handlePhysButton(uint8_t idx, bool isLong) {
  uint32_t now = millis();
  lastInteractMs = now;

  if (idx == 4) {
    if (isLong) { startSetupHotspot(); return; }
    if (screen == SCR_HOME) { menuCursor = 0; setScroll = 0; drawSettingsMenu(); }
    else { screen = SCR_HOME; stageBlocked = false; drawStaticChrome(); startClip(pickAmbientClip(), false, 255, 255); }
    return;
  }

  if (screen == SCR_HOME) {
    if (idx == 0) performAction("shot");
    else if (idx == 1) performAction("water");
    else if (idx == 2) openGameMenu();
    else {
      if (isLong) { menuCursor = 0; setScroll = 0; drawSettingsMenu(); }
      else performAction("nap");
    }
    return;
  }

  if (screen == SCR_GAME_MENU) {
    if (idx == 0) { menuCursor = (uint8_t)((menuCursor + GAME_ITEM_COUNT - 1) % GAME_ITEM_COUNT); drawGameMenu(); }
    else if (idx == 2) { menuCursor = (uint8_t)((menuCursor + 1) % GAME_ITEM_COUNT); drawGameMenu(); }
    else if (idx == 1) launchGameByIndex(menuCursor);
    else { screen = SCR_HOME; stageBlocked = false; drawStaticChrome(); startClip(pickAmbientClip(), false, 255, 255); }
    return;
  }

  if (screen == SCR_SHOP) {
    if (idx == 3) { screen = SCR_HOME; stageBlocked = false; drawStaticChrome(); startClip(pickAmbientClip(), false, 255, 255); }
    else buyShopItem(idx, true);
    return;
  }

  if (screen == SCR_STATS) {
    if (idx == 3 || idx == 1) { menuCursor = 4; drawSettingsMenu(); }
    return;
  }

  if (screen == SCR_SPECIAL_ASK) {
    if (idx == 0) answerSpecialTime(true);
    else if (idx == 2) answerSpecialTime(false);
    return;
  }

  if (screen == SCR_SHOOTER) {
    if (idx == 3) { screen = SCR_HOME; stageBlocked = false; drawStaticChrome(); startClip(pickAmbientClip(), false, 255, 255); }
    return;
  }

  if (screen == SCR_CUPS && cupsPhase == CUPS_PICK) {
    if (idx <= 2) {
      pickedCup = idx;
      cupsPhase = CUPS_REVEAL;
      drawCupsPicker(pickedCup, true);
      mgTimerMs = now + 1600;
      setDialog(pickedCup == safeCup ? "Safe!! Water & Demon Coins!" : "DUD!! Drink the Hellspirytus!");
    } else { screen = SCR_HOME; stageBlocked = false; drawStaticChrome(); startClip(pickAmbientClip(), false, 255, 255); }
    return;
  }

  if (screen == SCR_COIN && coinPhase == COIN_PICK) {
    if (idx == 0 || idx == 2) {
      uint8_t pick = (idx == 0) ? 0 : 1;
      screen = SCR_HOME; stageBlocked = false;
      drawStaticChrome();
      if (pick == coinResult) {
        pet.coins += 18; pet.mood = (int16_t)constrain((int)pet.mood + 10, 0, 100);
        bool lvl = addXp(25);
        setDialog(coinResult == 0 ? "HEADS (Heaven)! +18c!" : "TAILS (Hell)! +18c!");
        startClip(CLIP_ACCEPT, false, lvl ? CLIP_VICTORY : CLIP_HAPPY, 255);
      } else {
        pet.mood = (int16_t)constrain((int)pet.mood - 10, 0, 100);
        setDialog(coinResult == 0 ? "It was HEADS! Burn." : "It was TAILS! Wrong guess!");
        startClip(CLIP_D_LIGHTER, false, CLIP_YANDERE, 255);
      }
      hudDirty = true; saveState();
    }
    return;
  }

  if (screen == SCR_ASK) {
    if (idx == 0) answerAsk(true);
    else if (idx == 2) answerAsk(false);
    return;
  }

  if (screen == SCR_SETTINGS) {
    if (idx == 0) { menuCursor = (uint8_t)((menuCursor + SETTING_COUNT - 1) % SETTING_COUNT); drawSettingsMenu(); }
    else if (idx == 2) { menuCursor = (uint8_t)((menuCursor + 1) % SETTING_COUNT); drawSettingsMenu(); }
    else if (idx == 1) execSettingItem(menuCursor);
    else { screen = SCR_HOME; stageBlocked = false; drawStaticChrome(); startClip(pickAmbientClip(), false, 255, 255); }
    return;
  }

  if (screen == SCR_ACH) {
    uint8_t tp = (uint8_t)((BADGE_COUNT + 5) / 6);
    if (idx == 0) { achPage = (achPage == 0) ? (uint8_t)(tp - 1) : (uint8_t)(achPage - 1); drawAchievements(); }
    else if (idx == 2) { achPage = (uint8_t)((achPage + 1) % tp); drawAchievements(); }
    else { menuCursor = 3; drawSettingsMenu(); }
    return;
  }

  if (screen == SCR_WIFI_LIST) {
    uint8_t start = wifiPage * WIFI_PER_PAGE;
    uint8_t onPage = (wifiNetCount > start) ? (uint8_t)min((int)(wifiNetCount - start), (int)WIFI_PER_PAGE) : 0;
    if (idx == 0 && onPage > 0) { menuCursor = (uint8_t)((menuCursor + onPage - 1) % onPage); drawWifiList(); }
    else if (idx == 2 && onPage > 0) { menuCursor = (uint8_t)((menuCursor + 1) % onPage); drawWifiList(); }
    else if (idx == 1 && onPage > 0) {
      uint8_t selIdx = (uint8_t)(start + menuCursor);
      if (selIdx < wifiNetCount) {
        if (wifiNets[selIdx].open) joinSelectedOpenWifi(wifiNets[selIdx].ssid);
        else { strncpy(kbSsid, wifiNets[selIdx].ssid, 32); kbPass[0] = '\0'; kbMode = 0; kbShow = false; drawWifiKeyboard(nullptr); }
      }
    } else { menuCursor = 1; drawSettingsMenu(); }
    return;
  }

  if (screen == SCR_AP_INFO && idx == 3) { stopSetupHotspot(); menuCursor = 0; drawSettingsMenu(); }
}

void pollButtons(uint32_t now) {
  for (uint8_t i = 0; i < 5; i++) {
    bool cur = digitalRead(physBtns[i].pin);
    if (physBtns[i].last == HIGH && cur == LOW) {
      physBtns[i].downMs = now;
      physBtns[i].longFired = false;
    } else if (cur == LOW && !physBtns[i].longFired && (now - physBtns[i].downMs > 1100)) {
      physBtns[i].longFired = true;
      handlePhysButton(i, true);
    } else if (physBtns[i].last == LOW && cur == HIGH) {
      if (!physBtns[i].longFired && (now - physBtns[i].downMs > 25)) {
        handlePhysButton(i, false);
      }
    }
    physBtns[i].last = cur;
  }
}

// ===================== TOUCH HANDLER =========================
void handleTouch(int16_t sx, int16_t sy, uint32_t now) {
  if (screen == SCR_WIFI_KB) {
    if (sy <= 30 && sx >= 174) { drawStaticChrome(); drawWifiList(); return; }
    if (sy >= 68 && sy < 236) {
      int r = (sy - 68) / 42, c = sx / 24;
      if (r >= 0 && r < 4 && c >= 0 && c < 10) {
        size_t len = strlen(kbPass);
        if (len < 63) {
          kbPass[len] = KB_ROWS[kbMode][r][c]; kbPass[len + 1] = '\0';
          drawKbPasswordField();
        }
      }
      return;
    }
    if (sy >= 240 && sy <= 274) {
      if (sx < 66) { kbMode = (uint8_t)((kbMode + 1) % 3); drawWifiKeyboard(nullptr); }
      else if (sx < 166) { size_t len = strlen(kbPass); if (len < 63) { kbPass[len] = ' '; kbPass[len + 1] = '\0'; drawKbPasswordField(); } }
      else { size_t len = strlen(kbPass); if (len > 0) { kbPass[len - 1] = '\0'; drawKbPasswordField(); } }
      return;
    }
    if (sy >= 280) {
      if (sx < 70) { kbShow = !kbShow; drawWifiKeyboard(nullptr); }
      else if (sx < 138) { kbPass[0] = '\0'; drawKbPasswordField(); }
      else {
        bool ok = connectToNetwork(String(kbSsid), String(kbPass), true);
        if (ok) {
          screen = SCR_HOME; stageBlocked = false; lastInteractMs = millis();
          char m[72]; snprintf(m, sizeof(m), "Joined! http://%s/", WiFi.localIP().toString().c_str());
          setDialog(m); drawStaticChrome(); startClip(CLIP_HAPPY, false, 255, 255);
        } else drawWifiKeyboard("Connect failed! Check password");
      }
    }
    return;
  }

  if (screen == SCR_ASK && sy >= BTN_Y - 4)         { answerAsk(sx < 120); return; }
  if (screen == SCR_SPECIAL_ASK && sy >= BTN_Y - 4) { answerSpecialTime(sx < 120); return; }

  // Bottom 4 home buttons (non-blocking press flash!)
  if (sy >= BTN_Y - 2) {
    for (int i = 0; i < 4; i++) {
      if (sx >= HOME_BTNS[i].x - 2 && sx <= HOME_BTNS[i].x + HOME_BTNS[i].w + 2) {
        flashBtnIdx = (int8_t)i;
        flashBtnUntilMs = now + 110;
        drawHomeButtons(i);
        if (i == 0) performAction("shot");
        else if (i == 1) performAction("water");
        else if (i == 2) openGameMenu();
        else performAction("nap");
        return;
      }
    }
    return;
  }

  // On HOME ONLY: giant 74x40px Settings hitbox (zero collision with sub-menu UP/row 0!)
  if (screen == SCR_HOME && sx >= 166 && sy < 40) {
    menuCursor = 0; setScroll = 0;
    drawSettingsMenu();
    return;
  }

  // Exact non-overlapping bounding boxes for SCR_SETTINGS
  if (screen == SCR_SETTINGS) {
    if (sx >= 32 && sx <= 208 && sy >= STAGE_Y + 150 && sy <= STAGE_Y + 186) {
      screen = SCR_HOME; stageBlocked = false; drawStaticChrome(); startClip(pickAmbientClip(), false, 255, 255); return;
    }
    if (sx >= 182 && sy >= STAGE_Y + 4 && sy <= STAGE_Y + 75) {
      if (setScroll > 0) setScroll--;
      menuCursor = setScroll; drawSettingsMenu(); return;
    }
    if (sx >= 182 && sy >= STAGE_Y + 77 && sy <= STAGE_Y + 148) {
      if (setScroll + MENU_VISIBLE < SETTING_COUNT) setScroll++;
      menuCursor = setScroll; drawSettingsMenu(); return;
    }
    for (uint8_t r = 0; r < MENU_VISIBLE; r++) {
      int16_t ry = STAGE_Y + 6 + r * 36;
      if (sx >= 4 && sx <= 180 && sy >= ry && sy <= ry + 32) {
        uint8_t idx = (uint8_t)(setScroll + r);
        if (idx < SETTING_COUNT) { menuCursor = idx; execSettingItem(idx); }
        return;
      }
    }
    return;
  }

  if (screen == SCR_STATS) {
    if (sx >= 32 && sx <= 208 && sy >= STAGE_Y + 152 && sy <= STAGE_Y + 186) { menuCursor = 4; drawSettingsMenu(); }
    return;
  }

  if (screen == SCR_SHOP) {
    if (sx >= 32 && sx <= 208 && sy >= STAGE_Y + 150 && sy <= STAGE_Y + 186) {
      screen = SCR_HOME; stageBlocked = false; drawStaticChrome(); startClip(pickAmbientClip(), false, 255, 255); return;
    }
    for (uint8_t i = 0; i < 4; i++) {
      int16_t bx = 6 + (i % 2) * 116, by = STAGE_Y + 20 + (i / 2) * 64;
      if (sx >= bx && sx <= bx + 112 && sy >= by && sy <= by + 58) {
        buyShopItem(i, true); return;
      }
    }
    return;
  }

  if (screen == SCR_ACH) {
    uint8_t tp = (uint8_t)((BADGE_COUNT + 5) / 6);
    if (sy >= STAGE_Y + 153 && sy <= STAGE_Y + 186) {
      if (sx >= 6 && sx <= 82)        { achPage = (achPage == 0) ? (uint8_t)(tp - 1) : (uint8_t)(achPage - 1); drawAchievements(); }
      else if (sx >= 84 && sx <= 158) { achPage = (uint8_t)((achPage + 1) % tp); drawAchievements(); }
      else if (sx >= 160 && sx <= 234){ menuCursor = 3; drawSettingsMenu(); }
      return;
    }
    for (int i = 0; i < 6; i++) {
      uint8_t id = (uint8_t)(achPage * 6 + i);
      if (id >= BADGE_COUNT) break;
      int16_t bx = 8 + (i % 2) * 114, by = STAGE_Y + 21 + (i / 2) * 44;
      if (sx >= bx && sx <= bx + 108 && sy >= by && sy <= by + 41) {
        char m[76];
        bool has = (pet.achMask & (1U << id)) != 0;
        snprintf(m, sizeof(m), "%s%s: %s", has ? "[OK] " : "[LOCK] ", BADGE_NAMES[id], BADGE_HINTS[id]);
        setDialog(m); return;
      }
    }
    return;
  }

  if (screen == SCR_AP_INFO) {
    if (sx >= 32 && sx <= 208 && sy >= STAGE_Y + 148 && sy <= STAGE_Y + 186) { stopSetupHotspot(); menuCursor = 0; drawSettingsMenu(); }
    return;
  }

  if (screen == SCR_WIFI_LIST) {
    if (sy >= STAGE_Y + 153 && sy <= STAGE_Y + 186) {
      uint8_t tp = (wifiNetCount == 0) ? 1 : (uint8_t)((wifiNetCount + WIFI_PER_PAGE - 1) / WIFI_PER_PAGE);
      if (sx >= 4 && sx <= 61)        { wifiPage = (wifiPage == 0) ? (uint8_t)(tp - 1) : (uint8_t)(wifiPage - 1); drawWifiList(); }
      else if (sx >= 63 && sx <= 119) scanWifiWithLoading();
      else if (sx >= 121 && sx <= 177){ wifiPage = (uint8_t)((wifiPage + 1) % tp); drawWifiList(); }
      else if (sx >= 179 && sx <= 236){ menuCursor = 1; drawSettingsMenu(); }
      return;
    }
    uint8_t start = wifiPage * WIFI_PER_PAGE;
    for (uint8_t r = 0; r < WIFI_PER_PAGE; r++) {
      uint8_t idx = (uint8_t)(start + r);
      if (idx >= wifiNetCount) break;
      int16_t ry = STAGE_Y + 20 + r * 33;
      if (sx >= 4 && sx <= 236 && sy >= ry && sy <= ry + 30) {
        if (wifiNets[idx].open) joinSelectedOpenWifi(wifiNets[idx].ssid);
        else { strncpy(kbSsid, wifiNets[idx].ssid, 32); kbPass[0] = '\0'; kbMode = 0; kbShow = false; drawWifiKeyboard(nullptr); }
        return;
      }
    }
    return;
  }

  // Exact non-overlapping bounding boxes for SCR_GAME_MENU
  if (screen == SCR_GAME_MENU) {
    if (sx >= 32 && sx <= 208 && sy >= STAGE_Y + 150 && sy <= STAGE_Y + 186) {
      screen = SCR_HOME; stageBlocked = false; drawStaticChrome(); startClip(pickAmbientClip(), false, 255, 255); return;
    }
    if (sx >= 182 && sy >= STAGE_Y + 4 && sy <= STAGE_Y + 75) {
      if (gameScroll > 0) gameScroll--;
      menuCursor = gameScroll; drawGameMenu(); return;
    }
    if (sx >= 182 && sy >= STAGE_Y + 77 && sy <= STAGE_Y + 148) {
      if (gameScroll + MENU_VISIBLE < GAME_ITEM_COUNT) gameScroll++;
      menuCursor = gameScroll; drawGameMenu(); return;
    }
    for (uint8_t r = 0; r < MENU_VISIBLE; r++) {
      int16_t ry = STAGE_Y + 6 + r * 36;
      if (sx >= 4 && sx <= 180 && sy >= ry && sy <= ry + 32) {
        uint8_t idx = (uint8_t)(gameScroll + r);
        if (idx < GAME_ITEM_COUNT) { menuCursor = idx; launchGameByIndex(idx); }
        return;
      }
    }
    return;
  }

  if (screen == SCR_CUPS && cupsPhase == CUPS_PICK && sy >= STAGE_Y + 50 && sy <= STAGE_Y + 184) {
    pickedCup = (sx < 83) ? 0 : (sx < 157 ? 1 : 2);
    cupsPhase = CUPS_REVEAL;
    drawCupsPicker(pickedCup, true);
    mgTimerMs = now + 1600;
    setDialog(pickedCup == safeCup ? "Safe!! Water & Demon Coins!" : "DUD!! Drink the Hellspirytus!");
    return;
  }

  if (screen == SCR_COIN && coinPhase == COIN_PICK && sy >= STAGE_Y + 60) {
    handlePhysButton(sx < 120 ? 0 : 2, false);
    return;
  }

  if (screen == SCR_ASK || screen == SCR_SPECIAL_ASK) return;

  // HOME: ONLY the Game Boy dialogue box triggers chats / YES-NO prompts!
  if (screen == SCR_HOME && sy >= BOX_Y && sy < METER_Y) {
    if (pet.sleeping) { performAction("pet"); return; }
    uint32_t roll = esp_random() % 100;
    if (isSpecialBoostActive() && roll < 35) {
      openSpecialTimePrompt();  // Natural cue when tipsy & low mood (1/2 boost!)
    } else if ((pet.mood < 30 && roll < 65) || (pet.tipsy < 90 && roll < 50)) {
      openAskDialog();
    } else {
      const char* line = (pet.mood < 30)
        ? pickNonRepeat(NO_QUOTES, 4, lastNoQ)
        : ((pet.mood < 70)
          ? pickNonRepeat(LOW_MOOD_QUOTES, 5, lastLowQ)
          : pickNonRepeat(PAT_QUOTES, 8, lastPatQ));
      setDialog(line);
      scheduleAutoSleep(now);
    }
    return;
  }

  // Stage tap: wakes if sleeping, or quiet pat reaction ONLY (never hits giant SET tab!)
  if (screen == SCR_HOME && sy >= STAGE_Y && sy < BOX_Y && !(sx >= 166 && sy < 40)) {
    performAction("pet");
  }
}

// Unified settled-tap & swipe tracker for GAME, SETTINGS, WIFI_LIST, ACH menus
void pollSwipeOrTap(uint32_t now) {
  int16_t sx = 0, sy = 0;
  bool touching = readScreenTouch(sx, sy);
  if (touching && !swipeActive && (now - lastTouchMs > 180)) {
    swipeActive = true; swipeMisses = 0;
    swipeStartX = sx; swipeStartY = sy; swipeLastX = sx; swipeLastY = sy;
    tapSumX = 0; tapSumY = 0; tapCount = 0;  // Skip noisy 1st touch-down sample!
  } else if (touching && swipeActive) {
    swipeMisses = 0;
    if (abs(sy - swipeLastY) < 60 && abs(sx - swipeLastX) < 60) {
      swipeLastX = sx; swipeLastY = sy;
      tapSumX += sx; tapSumY += sy; tapCount++;
    }
  } else if (!touching && swipeActive) {
    swipeMisses++;
    if (swipeMisses >= 3) {
      swipeActive = false; swipeMisses = 0;
      lastTouchMs = now;
      int16_t tx = (tapCount > 0) ? (int16_t)(tapSumX / (int32_t)tapCount) : swipeStartX;
      int16_t ty = (tapCount > 0) ? (int16_t)(tapSumY / (int32_t)tapCount) : swipeStartY;
      int16_t dx = swipeLastX - swipeStartX;
      int16_t dy = swipeLastY - swipeStartY;
      Serial.printf("TAP (%d,%d) dy=%d scr=%u\n", tx, ty, dy, (unsigned)screen);

      if (screen == SCR_GAME_MENU && tx < 180 && ty >= STAGE_Y && ty <= STAGE_Y + 148 && abs(dy) >= 28) {
        if (dy < 0 && gameScroll + MENU_VISIBLE < GAME_ITEM_COUNT) gameScroll++;
        else if (dy > 0 && gameScroll > 0) gameScroll--;
        menuCursor = gameScroll; drawGameMenu();
        return;
      }
      if (screen == SCR_SETTINGS && tx < 180 && ty >= STAGE_Y && ty <= STAGE_Y + 148 && abs(dy) >= 28) {
        if (dy < 0 && setScroll + MENU_VISIBLE < SETTING_COUNT) setScroll++;
        else if (dy > 0 && setScroll > 0) setScroll--;
        menuCursor = setScroll; drawSettingsMenu();
        return;
      }
      if (screen == SCR_WIFI_LIST && abs(dx) >= 34 && wifiNetCount > WIFI_PER_PAGE) {
        uint8_t tp = (uint8_t)((wifiNetCount + WIFI_PER_PAGE - 1) / WIFI_PER_PAGE);
        if (dx < 0) wifiPage = (uint8_t)((wifiPage + 1) % tp);
        else wifiPage = (wifiPage == 0) ? (uint8_t)(tp - 1) : (uint8_t)(wifiPage - 1);
        drawWifiList();
        return;
      }
      if (screen == SCR_ACH && abs(dx) >= 34) {
        uint8_t tp = (uint8_t)((BADGE_COUNT + 5) / 6);
        if (dx < 0) achPage = (uint8_t)((achPage + 1) % tp);
        else achPage = (achPage == 0) ? (uint8_t)(tp - 1) : (uint8_t)(achPage - 1);
        drawAchievements();
        return;
      }
      handleTouch(tx, ty, now);
    }
  }
}

// ===================== POWER-ON BOOT INTRO ===================
uint16_t* bootFb = nullptr;

int JPEGDrawBootFb(JPEGDRAW *pDraw) {
  if (!bootFb) return 0;
  int dx = pDraw->x, dy = pDraw->y;
  int w = pDraw->iWidth, h = pDraw->iHeight;
  if (dx >= SCR_W || dy >= SCR_H) return 1;
  if (dx + w > SCR_W) w = SCR_W - dx;
  if (dy + h > SCR_H) h = SCR_H - dy;
  if (w <= 0 || h <= 0) return 1;
  const uint16_t* src = pDraw->pPixels;
  for (int row = 0; row < h; row++) {
    memcpy(bootFb + (dy + row) * SCR_W + dx, src + row * pDraw->iWidth, (size_t)w * 2);
  }
  return 1;
}

void playBootIntro() {
  selectTft();
  tft.fillScreen(0x0000);
  // Temporary full-screen 240x320 PSRAM buffer (freed immediately after intro = 0 B idle cost!)
#if defined(BOARD_HAS_PSRAM) || defined(CONFIG_SPIRAM)
  bootFb = (uint16_t*)ps_malloc((size_t)SCR_W * (size_t)SCR_H * sizeof(uint16_t));
#else
  bootFb = nullptr;
#endif
  const int16_t vx = (SCR_W - (int16_t)BOOT_W) / 2;
  const int16_t vy = (SCR_H - (int16_t)BOOT_H) / 2;
  const bool useBootFb = (bootFb != nullptr && BOOT_W == SCR_W && BOOT_H == SCR_H);
  uint16_t lastUnique = 65535;
  bool skipped = false;
  uint32_t startAll = millis();

  for (uint16_t ti = 0; ti < BOOT_TIMELINE_LEN; ti++) {
    uint16_t fi = pgm_read_word(&BOOT_FRAME_MAP[ti]);
    if (fi != lastUnique && fi < BOOT_UNIQUE_COUNT) {
      uint32_t off = pgm_read_dword(&BOOT_FRAME_OFFSETS[fi]);
      uint32_t len = pgm_read_dword(&BOOT_FRAME_LENGTHS[fi]);
      if (useBootFb) {
        if (jpeg.openFLASH((uint8_t*)(BOOT_VIDEO_DATA + off), (int)len, JPEGDrawBootFb)) {
          jpeg.setPixelType(RGB565_BIG_ENDIAN);
          jpeg.decode(0, 0, 0);
          jpeg.close();
          selectTft();
          tft.startWrite();
          tft.setAddrWindow(0, 0, BOOT_W, BOOT_H);
          tft.writePixels(bootFb, (uint32_t)BOOT_W * (uint32_t)BOOT_H, true, true);
          tft.endWrite();
        }
      } else {
        selectTft();
        if (jpeg.openFLASH((uint8_t*)(BOOT_VIDEO_DATA + off), (int)len, JPEGDrawDirect)) {
          jpeg.setPixelType(RGB565_LITTLE_ENDIAN);
          tft.startWrite();
          jpeg.decode(vx, vy, 0);
          tft.endWrite();
          jpeg.close();
        }
      }
      lastUnique = fi;
    }

    // Exact 30 FPS timeline pacing with tap or BOOT button skip after 400ms
    uint32_t targetMs = startAll + ((uint32_t)(ti + 1) * 1000UL) / (uint32_t)BOOT_FPS;
    while ((int32_t)(millis() - targetMs) < 0) {
      if (millis() - startAll > 400UL) {
        int16_t sx, sy;
        if (digitalRead(BTN_BOOT) == LOW || readScreenTouch(sx, sy)) { skipped = true; break; }
      }
      delay(2);
    }
    if (!skipped && millis() - startAll > 400UL) {
      int16_t sx, sy;
      if (digitalRead(BTN_BOOT) == LOW || readScreenTouch(sx, sy)) skipped = true;
    }
    if (skipped) break;
  }

  if (bootFb) { free(bootFb); bootFb = nullptr; }
  while (digitalRead(BTN_BOOT) == LOW) delay(15);
  lastTouchMs = millis();
}

// ===================== SETUP & LOOP ==========================
void setup() {
  Serial.begin(115200);
  delay(150);

  // Ensure onboard RGB LED is strictly OFF immediately at boot
  // Ensure onboard WS2812 RGB LED is strictly OFF immediately at boot
  writeRgbForce(0, 0, 0);
  if (LED_TARGET_PIN != RGB_LED_PIN) rgbLedWrite(RGB_LED_PIN, 0, 0, 0);

  for (uint8_t i = 0; i < 5; i++) pinMode(physBtns[i].pin, INPUT_PULLUP);
  pinMode(TFT_BL, OUTPUT);
  pinMode(TOUCH_CS, OUTPUT); digitalWrite(TOUCH_CS, HIGH);
  pinMode(TFT_CS, OUTPUT);   digitalWrite(TFT_CS, HIGH);

  loadState();
  applyBrightness();
  initFramebuffer();

  SPI.begin(TFT_SCK, TFT_MISO, TFT_MOSI, -1);
  tft.begin(SPI_HZ);
  tft.setRotation(tcal.tftRot);
  ts.begin(SPI);
  ts.setRotation(0);

  tft.fillScreen(C_BG);
  if (digitalRead(BTN_BOOT) == LOW || tcal.ver != CAL_VER) {
    runCalibration();
  }
  playBootIntro();

  drawStaticChrome();
  if (savedSsid.length() > 0) connectToNetwork(savedSsid, savedPass, false);
  else if (strlen(WIFI_SSID) > 0) connectToNetwork(String(WIFI_SSID), String(WIFI_PASSWORD), false);
  else showLoadingScreen(900, "Ready! Gear->HOTSPOT for Wi-Fi");

  uint32_t now = millis();
  scheduleAutoSleep(now);
  scheduleNextIdleEvent(now);
  scheduleNextDecay(now);
  lastSaveMs = now;
  lastWifiCheckMs = now;
  fpsWindowMs = now;

  setDialog(pickNonRepeat(IDLE_QUOTES, 7, lastIQ));
  drawStaticChrome();
  startClip(pickAmbientClip(), false, 255, 255);
  Serial.println("Femme Soule Pandemonium Deluxe Ready! Type 'help' for serial commands.");
}

void loop() {
  if (wifiConnected || apActive) server.handleClient();

  // Deferred phone hotspot Wi-Fi join (runs cleanly AFTER HTTP response finishes!)
  if (pendingWifiJoin) {
    pendingWifiJoin = false;
    String ss = pendingSsid, pw = pendingPass;
    pendingSsid = ""; pendingPass = "";
    delay(200);
    bool ok = connectToNetwork(ss, pw, true);
    screen = SCR_HOME; stageBlocked = false; lastInteractMs = millis();
    setDialog(ok ? "Wi-Fi Joined via Phone!" : "Phone Wi-Fi failed! Retry?");
    drawStaticChrome();
    startClip(ok ? CLIP_HAPPY : CLIP_SIGH, false, 255, 255);
  }

  while (Serial.available()) {
    char c = (char)Serial.read();
    if (c == '\n' || c == '\r') { handleSerialLine(serialBuf); serialBuf = ""; }
    else if (serialBuf.length() < 120) serialBuf += c;
  }

  uint32_t now = millis();
  pollButtons(now);
  tickMoodLed(now);

  // Clear non-blocking button press flash
  if (flashBtnIdx >= 0 && now >= flashBtnUntilMs) {
    flashBtnIdx = -1;
    if (screen != SCR_ASK && screen != SCR_SPECIAL_ASK && screen != SCR_SHOOTER && screen != SCR_WIFI_KB) {
      drawHomeButtons(-1);
    }
  }

  // Expire 2-tap Reset confirmation cleanly
  if (resetConfirmArmed && now >= resetConfirmUntilMs) {
    resetConfirmArmed = false;
    if (screen == SCR_SETTINGS) drawSettingsMenu();
  }

  // Periodic Wi-Fi auto-reconnect (silent, non-blocking)
  if (!apActive && savedSsid.length() > 0 && now - lastWifiCheckMs >= WIFI_RETRY_MS) {
    lastWifiCheckMs = now;
    if (WiFi.status() != WL_CONNECTED) {
      if (wifiConnected) { wifiConnected = false; drawTopBar(false); }
      WiFi.begin(savedSsid.c_str(), savedPass.c_str());
    } else if (!wifiConnected) {
      wifiConnected = true;
      configTime(TZ_OFFSET_SEC, 0, "pool.ntp.org", "time.nist.gov");
      MDNS.end();
      if (MDNS.begin(WIFI_HOSTNAME)) MDNS.addService("http", "tcp", 80);
      if (!webStarted) { setupWebServer(); webStarted = true; }
      drawTopBar(false);
    }
  }

  // Touch routing
  if (screen == SCR_SHOOTER) {
    tickShotBlaster(now);
  } else if (screen == SCR_GAME_MENU || screen == SCR_SETTINGS || screen == SCR_WIFI_LIST || screen == SCR_ACH) {
    pollSwipeOrTap(now);
  } else {
    swipeActive = false; swipeMisses = 0;
    uint32_t deb = (screen == SCR_WIFI_KB) ? 130UL : 220UL;
    if (now - lastTouchMs > deb) {
      int16_t sx, sy;
      if (readScreenTouch(sx, sy)) {
        lastTouchMs = now;
        handleTouch(sx, sy, now);
      }
    }
  }

  // 3-Cup Shots phase progression
  if (screen == SCR_CUPS) {
    if (cupsPhase == CUPS_SHUFFLE && now >= mgTimerMs) {
      cupsPhase = CUPS_PICK;
      drawCupsPicker(-1, false);
    } else if (cupsPhase == CUPS_REVEAL && now >= mgTimerMs) {
      screen = SCR_HOME; stageBlocked = false;
      drawStaticChrome();
      if (pickedCup == safeCup) {
        pet.coins += 25; pet.mood = (int16_t)constrain((int)pet.mood + 12, 0, 100);
        bool lvl = addXp(35);
        setDialog("Nice eye, Darling! +25c & XP!");
        startClip(lvl ? CLIP_VICTORY : CLIP_CHEERS_B, false, CLIP_D_CHEERS, 255);
      } else {
        pet.drinks++;
        if (!checkAndTriggerPukeMilestone(false)) {
          pet.tipsy = (int16_t)constrain((int)pet.tipsy + applyTipsyGain(20), 0, 100);
          applyTipsyMoodRule();
          setDialog("DUD! Forced Hellspirytus shot!");
          startClip(CLIP_RESULT_C, false, CLIP_D_DRINK, 255);
        }
      }
      lastInteractMs = now; hudDirty = true; saveState();
    }
  }

  // Offline Tamagotchi clock catch-up once NTP syncs after boot
  if (!offlineCatchupDone && savedEpoch > 100000UL && time(nullptr) > 100000) {
    offlineCatchupDone = true;
    uint32_t nowEp = (uint32_t)time(nullptr);
    if (nowEp > savedEpoch + 300UL) {
      uint32_t awaySec = min(nowEp - savedEpoch, (uint32_t)(86400UL * 7UL));
      uint32_t steps = awaySec / 300UL;  // 1 step per 5 min away
      if (steps > 0) {
        int eGain = pet.sleeping ? (int)min(steps * 6UL, 100UL) : (int)min(steps * 2UL, 60UL);
        pet.energy = (int16_t)constrain((int)pet.energy + eGain, 0, 100);
        pet.tipsy  = (int16_t)constrain((int)pet.tipsy - (int)min(steps * 5UL, 100UL), 0, 100);
        if (screen == SCR_HOME) {
          char wm[64];
          if (awaySec >= 3600UL) snprintf(wm, sizeof(wm), "Back after %luh! Feeling rested~", (unsigned long)(awaySec / 3600UL));
          else snprintf(wm, sizeof(wm), "Back after %lum! Missed me, Darling?", (unsigned long)(awaySec / 60UL));
          setDialog(wm);
        }
        hudDirty = true;
        saveState();
      }
    }
  }

  // State-correlated idle events (works from ANY ambient clip; respects reading hold!)
  if (screen == SCR_HOME && !pet.sleeping && isAmbientClip(anim.clipId) &&
      now >= nextIdleEventMs && now >= dlgHoldUntilMs &&
      (now - lastInteractMs + 10000UL < nextAutoSleepMs)) {
    uint8_t r = (uint8_t)(esp_random() % 4);
    if (pet.mood < 30) {
      // Very angry / furious (0-29% mood)
      if (r == 0)      { setDialog(pickNonRepeat(NO_QUOTES, 4, lastNoQ));       startClip(CLIP_STARE_RED, true,  255, 255); }
      else if (r == 1) { setDialog(pickNonRepeat(LOW_MOOD_QUOTES, 5, lastLowQ));startClip(CLIP_YANDERE,   true,  255, 255); }
      else if (r == 2) { setDialog("Don't push me, Darling... Burn.");          startClip(CLIP_D_LIGHTER, false, CLIP_YANDERE, 255); }
      else             { setDialog("Apologize... say YES next time.");          startClip(CLIP_SIDEEYE,   true,  255, 255); }
    } else if (isSpecialBoostActive() && r < 2) {
      // Visual & dialogue clue for 1/2 boosted Special Time!
      setDialog("Tipsy & moody... try Special Time?");
      startClip(r == 0 ? CLIP_DROOL : CLIP_TIPSY, true, 255, 255);
    } else if (pet.mood < 70) {
      // Annoyed / upset (30-69% mood)
      if (r == 0)      { setDialog(pickNonRepeat(LOW_MOOD_QUOTES, 5, lastLowQ));startClip(CLIP_SIDEEYE, true,  255, 255); }
      else if (r == 1) { setDialog(pickNonRepeat(BORED_QUOTES, 4, lastBQ));     startClip(CLIP_BORED_A, false, 255, 255); }
      else if (r == 2) { setDialog(pickNonRepeat(BORED_QUOTES, 4, lastBQ));     startClip(CLIP_BORED_B, false, 255, 255); }
      else             { setDialog("Hmph. Buy me a drink maybe?");              startClip(CLIP_SIGH,    true,  255, 255); }
    } else if (pet.energy <= 20) {
      // Exhausted (0-20% energy)
      if (r == 0)      { setDialog("My candles are fading... Nap?");          startClip(CLIP_SIGH,    true,  255, 255); }
      else if (r == 1) { setDialog("Running on fumes, Darling...");             startClip(CLIP_BORED_A, false, 255, 255); }
      else             { setDialog("Need H2O or a quick nap...");               startClip(CLIP_BORED_B, false, 255, 255); }
    } else if (pet.tipsy >= 70) {
      // Happy drunk
      if (r == 0)      { setDialog("Hehe... room's spinning, Darling~");        startClip(CLIP_TIPSY,      false, CLIP_BLUSH, 255); }
      else if (r == 1) { setDialog("Pick a glass, land based creature.");       startClip(CLIP_FLIP_GLASS, false, 255, 255); }
      else if (r == 2) { setDialog("Hail Pandemonium!!");                       startClip(CLIP_HORNS,      false, 255, 255); }
      else             { setDialog(pickNonRepeat(IDLE_QUOTES, 7, lastIQ));      startClip(CLIP_GIGGLE,     true,  255, 255); }
    } else if (pet.tipsy <= 15 && r == 0) {
      // Sober craving
      setDialog("Too sober... pour one, Darling?");
      startClip(CLIP_DROOL, true, 255, 255);
    } else {
      uint8_t k = (uint8_t)(esp_random() % 6);
      if (k == 0)      { setDialog("Ooh!! Suddenly feeling AMAZING!!");         startClip(CLIP_RESULT_C,   false, CLIP_HAPPY, 255); }
      else if (k == 1) { setDialog("Peekaboo, Darling~");                       startClip(CLIP_PEEK_BOT,   true,  255, 255); }
      else if (k == 2) { setDialog("Peeking from the corner...");               startClip(CLIP_PEEK_SIDE,  true,  255, 255); }
      else if (k == 3) { setDialog("Pick a glass, land based creature.");       startClip(CLIP_FLIP_GLASS, false, 255, 255); }
      else if (k == 4) { setDialog("Hail Pandemonium!!");                       startClip(CLIP_HORNS,      false, 255, 255); }
      else             { setDialog(pickNonRepeat(IDLE_QUOTES, 7, lastIQ));      startClip(CLIP_SMUG,       true,  255, 255); }
    }
    scheduleNextIdleEvent(now);
  }

  // Randomized auto-sleep (5-7 min; halves wait if exhausted <= 10% energy!)
  uint32_t sleepWait = (pet.energy <= 10) ? (nextAutoSleepMs / 2UL) : nextAutoSleepMs;
  if (screen == SCR_HOME && !pet.sleeping && isAmbientClip(anim.clipId) &&
      (now - lastInteractMs >= sleepWait)) {
    pet.sleeping = true;
    setDialog(pet.mood < 30 ? "Hmph... sleeping mad at you." : "zzz... wake me for more shots...");
    startClip(CLIP_SLEEP, false, 255, 255);
    scheduleAutoSleep(now);
    markDirty(); hudDirty = true;
  }

  // Randomized slow stat tick (2.5-4.0 min) with 3-bar correlation!
  if (now >= nextDecayMs) {
    scheduleNextDecay(now);
    if (pet.sleeping) {
      int eAdd = pet.ownedUsagi ? 10 : 8;  // Usagi plushie gives extra restful sleep!
      pet.energy = (int16_t)constrain((int)pet.energy + eAdd, 0, 100);
      pet.tipsy  = (int16_t)constrain((int)pet.tipsy - 4, 0, 100);
      if (pet.ownedUsagi && pet.mood < 100) pet.mood++;
    } else {
      int eDrop = (pet.tipsy >= 75) ? 3 : 2;  // Drinking hard tires her out faster
      pet.energy = (int16_t)constrain((int)pet.energy - eDrop, 0, 100);
      if (pet.tipsy > 0) pet.tipsy = (int16_t)constrain((int)pet.tipsy - 2, 0, 100);
      // Angry mood (< 30%) stays stubborn until you cheer her up!
      if (pet.mood > 55) pet.mood--;
      else if (pet.mood >= 30 && pet.mood < 45) pet.mood++;
    }
    markDirty();
    if (screen != SCR_ASK && screen != SCR_SPECIAL_ASK && screen != SCR_SHOOTER && screen != SCR_WIFI_KB) hudDirty = true;
  }

  saveStateIfDirty(now);

  if (screen != SCR_WIFI_KB && screen != SCR_SHOOTER) {
    if (hudDirty) {
      drawTopBar(false);
      drawMeters(false);
      if (screen != SCR_ASK && screen != SCR_SPECIAL_ASK) drawHomeButtons(flashBtnIdx);
      hudDirty = false;
      lastClockCheckMs = now;
    } else if (now - lastClockCheckMs >= 1000UL) {
      lastClockCheckMs = now;
      drawTopBar(false);
    }
    tickDialog(now);
    tickAnimation(now);
  } else if (screen == SCR_SHOOTER) {
    tickDialog(now);
  }
  delay(2);
}
