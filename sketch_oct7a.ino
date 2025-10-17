#include <MCUFRIEND_kbv.h>
#include <Adafruit_GFX.h>
#include <TouchScreen.h>

// ---------------- Display ----------------
MCUFRIEND_kbv tft;
#define LCD_W 320
#define LCD_H 240

// ---------------- Touch (4-wire resistive) ----------------
// Pins (typical for MCUFRIEND shields on UNO/MEGA; adjust if needed)
#define YP A3
#define XM A2
#define YM 9
#define XP 8

#define MINPRESSURE 10
#define MAXPRESSURE 1000

// ---- CALIBRATION: run TouchScreen_Calibr_native and paste values here ----
#define TS_MINX 120
#define TS_MAXX 900
#define TS_MINY 100
#define TS_MAXY 940

// If touches feel mirrored/swapped, flip these:
#define SWAP_XY   false
#define INVERT_X  false
#define INVERT_Y  false

TouchScreen ts = TouchScreen(XP, YP, XM, YM, 300);

// ---------------- Colors ----------------
#define BLACK    0x0000
#define WHITE    0xFFFF
#define RED      0xF800
#define GREEN    0x07E0
#define GRAY     0x8410
#define BLUE     0x001F
#define YELLOW   0xFFE0
#define DARK     0x2104
#define TOAST_BG 0x39E7  // soft teal-ish
#define PANEL_BG 0x0841

// ---------------- Types & tiny helpers ----------------
struct Rect { int x,y,w,h; };

static inline int clampi(int v, int lo, int hi){ return v<lo?lo:(v>hi?hi:v); }

static bool inRect(int x, int y, const Rect& r) {
  return (x >= r.x && x <= r.x + r.w && y >= r.y && y <= r.y + r.h);
}

// generous hitbox for jittery touches
static bool inRectMargin(int x, int y, const Rect& r, int m=12) {
  return (x >= r.x - m && x <= r.x + r.w + m && y >= r.y - m && y <= r.y + r.h + m);
}

static void drawBtn(const Rect& r, const char* label, uint16_t fill=GRAY, uint16_t border=WHITE, uint16_t txt=BLACK, uint8_t tsz=2, int padx=8, int pady=6) {
  tft.fillRoundRect(r.x, r.y, r.w, r.h, 8, fill);
  tft.drawRoundRect(r.x, r.y, r.w, r.h, 8, border);
  tft.setTextColor(txt);
  tft.setTextSize(tsz);
  tft.setCursor(r.x + padx, r.y + pady);
  tft.print(label);
}

static void flashBtn(const Rect& r) {
  tft.drawRoundRect(r.x, r.y, r.w, r.h, 8, YELLOW);
  delay(40);
  tft.drawRoundRect(r.x, r.y, r.w, r.h, 8, WHITE);
}

static String humanAgo(unsigned long msAgo) {
  if (msAgo == 0) return String("—");
  unsigned long s = msAgo / 1000UL;
  if (s < 60) return String(s) + "s ago";
  unsigned long m = s / 60UL;
  if (m < 60) return String(m) + "m ago";
  unsigned long h = m / 60UL;
  if (h < 48) return String(h) + "h ago";
  unsigned long d = h / 24UL;
  return String(d) + "d ago";
}

// ---------------- App State ----------------
enum Screen { HOME=0, DETAIL=1 };
Screen currentScreen = HOME;
int selectedMachine = -1;

// Logs per machine
const uint8_t MAX_LOGS = 20;

struct Machine {
  const char* name;
  unsigned long logs[MAX_LOGS]; // millis() timestamps
  uint8_t count;
};

Machine machines[3] = {
  {"3D Printer #1", {0}, 0},
  {"3D Printer #2", {0}, 0},
  {"Laser Engraver", {0}, 0}
};

// ---------------- Layout ----------------
// Header
const Rect HEADER = {0, 0, LCD_W, 26};

// Home cards (3)
static Rect homeCard(int idx) {
  // 3 cards stacked vertically with gaps
  int top = 40 + idx * 62; // 40, 102, 164
  return Rect{20, top, 280, 50};
}

// Detail buttons (moved up & taller)
const Rect BTN_BACK       = {10, LCD_H - 44, 100, 36};
const Rect BTN_ADDLOG     = {(LCD_W - 200)/2, LCD_H - 88, 200, 40}; // higher and bigger

// Logs area
const Rect LOGS_PANEL     = {10, 36, LCD_W - 20, LCD_H - 140};

// Toast (temporary message) area
const Rect TOAST_BAR      = {0, HEADER.h, LCD_W, 18};

// ---------------- Touch Reading w/ averaging ----------------
static bool readTouch(int &tx, int &ty) {
  const uint8_t SAMPLES = 4;
  long ax = 0, ay = 0;
  uint8_t good = 0;

  for (uint8_t i=0; i<SAMPLES; i++) {
    TSPoint p = ts.getPoint();
    pinMode(XM, OUTPUT);
    pinMode(YP, OUTPUT);
    if (p.z >= MINPRESSURE && p.z <= MAXPRESSURE) {
      ax += p.x; ay += p.y;
      good++;
    }
    delay(4);
  }
  if (!good) return false;

  int rx = ax / good;
  int ry = ay / good;

  // Map raw -> screen
  int sx = map(rx, TS_MINX, TS_MAXX, 0, LCD_W);
  int sy = map(ry, TS_MINY, TS_MAXY, 0, LCD_H);

  if (SWAP_XY) { int t = sx; sx = sy; sy = t; }
  if (INVERT_X) sx = LCD_W - sx;
  if (INVERT_Y) sy = LCD_H - sy;

  // Clamp
  sx = clampi(sx, 0, LCD_W);
  sy = clampi(sy, 0, LCD_H);

  tx = sx; ty = sy;
  return true;
}

// ---------------- Drawing ----------------
static void drawHeader(const char* title) {
  tft.fillRect(HEADER.x, HEADER.y, HEADER.w, HEADER.h, BLUE);
  tft.drawRect(HEADER.x, HEADER.y, HEADER.w, HEADER.h, WHITE);
  tft.setTextColor(WHITE); tft.setTextSize(2);
  tft.setCursor(8, 4);
  tft.print(title);
  // clear toast area
  tft.fillRect(TOAST_BAR.x, TOAST_BAR.y, TOAST_BAR.w, TOAST_BAR.h, BLACK);
}

static void toast(const char* msg) {
  tft.fillRect(TOAST_BAR.x, TOAST_BAR.y, TOAST_BAR.w, TOAST_BAR.h, TOAST_BG);
  tft.drawRect(TOAST_BAR.x, TOAST_BAR.y, TOAST_BAR.w, TOAST_BAR.h, WHITE);
  tft.setTextColor(BLACK); tft.setTextSize(1);
  tft.setCursor(8, TOAST_BAR.y + 5);
  tft.print(msg);
}

static void drawHome() {
  tft.fillScreen(BLACK);
  drawHeader("Mendly - Home Maintenance");

  for (int i=0; i<3; i++) {
    Rect r = homeCard(i);
    tft.fillRoundRect(r.x, r.y, r.w, r.h, 8, DARK);
    tft.drawRoundRect(r.x, r.y, r.w, r.h, 8, WHITE);

    tft.setTextColor(WHITE); tft.setTextSize(2);
    tft.setCursor(r.x + 10, r.y + 14);
    tft.print(machines[i].name);

    // last log quick view
    tft.setTextSize(1);
    tft.setCursor(r.x + 12, r.y + 34);
    if (machines[i].count == 0) {
      tft.print("Last service: —");
    } else {
      unsigned long last = machines[i].logs[0];
      tft.print("Last service: ");
      tft.print(humanAgo(millis() - last));
    }
  }
}

static void drawLogsPanel(int idx) {
  tft.fillRoundRect(LOGS_PANEL.x, LOGS_PANEL.y, LOGS_PANEL.w, LOGS_PANEL.h, 6, PANEL_BG);
  tft.drawRoundRect(LOGS_PANEL.x, LOGS_PANEL.y, LOGS_PANEL.w, LOGS_PANEL.h, 6, WHITE);

  tft.setTextColor(WHITE);
  tft.setTextSize(2);
  tft.setCursor(LOGS_PANEL.x + 8, LOGS_PANEL.y + 6);
  tft.print("Service Logs");

  tft.setTextSize(1);
  int lineY = LOGS_PANEL.y + 28;

  if (machines[idx].count == 0) {
    tft.setCursor(LOGS_PANEL.x + 10, lineY + 4);
    tft.print("No logs yet. Tap 'Add Service' to create one.");
    return;
  }

  // Show newest first; list up to 12
  uint8_t show = (machines[idx].count < 12) ? machines[idx].count : 12;
  for (uint8_t i=0; i<show; i++) {
    unsigned long ts = machines[idx].logs[i];
    tft.setCursor(LOGS_PANEL.x + 10, lineY + i*14);
    tft.print("#");
    tft.print(i+1);
    tft.print("  ");
    tft.print(humanAgo(millis() - ts));
    tft.print("  (");
    tft.print(ts / 1000UL);
    tft.print(" s)");
  }
}

static void drawDetail(int idx) {
  tft.fillScreen(BLACK);
  char title[48];
  snprintf(title, sizeof(title), "Machine — %s", machines[idx].name);
  drawHeader(title);

  // Buttons
  drawBtn(BTN_ADDLOG, "Add Service", YELLOW, WHITE, BLACK, 2, 28, 10); // prominent
  drawBtn(BTN_BACK,   "Back",        GRAY,   WHITE, BLACK, 2);

  // Panel
  drawLogsPanel(idx);
}

// ---------------- Logic ----------------
static void addServiceLog(int idx) {
  // Insert newest at index 0 (shift older down)
  if (machines[idx].count < MAX_LOGS) {
    for (int i = machines[idx].count; i > 0; --i) {
      machines[idx].logs[i] = machines[idx].logs[i-1];
    }
    machines[idx].logs[0] = millis();
    machines[idx].count++;
  } else {
    // drop oldest
    for (int i = MAX_LOGS-1; i > 0; --i) {
      machines[idx].logs[i] = machines[idx].logs[i-1];
    }
    machines[idx].logs[0] = millis();
  }
  Serial.print("Added service to machine "); Serial.print(idx);
  Serial.print("  total logs="); Serial.println(machines[idx].count);
}

// ---------------- Arduino ----------------
void setup() {
  Serial.begin(9600);
  uint16_t id = tft.readID();
  if (id == 0xD3D3) id = 0x9486; // common fallback
  tft.begin(id);
  tft.setRotation(1); // Landscape

  drawHome();
}

void loop() {
  static unsigned long lastTap = 0;
  int x, y;
  if (!readTouch(x, y)) return;

  // lightweight debounce
  if (millis() - lastTap < 120) return;

  if (currentScreen == HOME) {
    for (int i=0; i<3; i++) {
      Rect r = homeCard(i);
      if (inRectMargin(x, y, r)) {
        flashBtn(r);
        selectedMachine = i;
        currentScreen = DETAIL;
        drawDetail(selectedMachine);
        // removed: toast("Opened details");
        lastTap = millis();
        return;
      }
    }
  } else if (currentScreen == DETAIL) {
    if (inRectMargin(x, y, BTN_ADDLOG)) {
      flashBtn(BTN_ADDLOG);
      if (selectedMachine >= 0) {
        addServiceLog(selectedMachine);
        drawDetail(selectedMachine); // refresh list
        toast("Service added");      // kept as requested
      } else {
        toast("No machine selected?");
      }
      lastTap = millis();
      return;
    }
    if (inRectMargin(x, y, BTN_BACK)) {
      flashBtn(BTN_BACK);
      currentScreen = HOME;
      selectedMachine = -1;
      drawHome();
      // removed: toast("Back to home");
      lastTap = millis();
      return;
    }
    // taps inside logs panel: no action yet
  }
  lastTap = millis();
}
