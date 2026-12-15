// Smart Pill Dispenser - NodeMCU (ESP8266)
// Board: NodeMCU 1.0 (ESP-12E Module) | Serial Monitor: 115200 baud | Uno UART: 9600 baud (D5=RX, D6=TX)

#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include <NTPClient.h>
#include <WiFiUdp.h>
#include <SoftwareSerial.h>

// ---------------- Wi-Fi & Timing Config ----------------
const char* WIFI_SSID = "YOUR_WIFI_SSID";
const char* WIFI_PASS = "YOUR_WIFI_PASSWORD";

const long UTC_OFFSET_SECONDS = 19800; // IST = UTC+5:30
const unsigned long MISSED_MS = 1200000UL; // 20 minutes
const unsigned long WIFI_RETRY_INTERVAL_MS = 15000UL;

// ---------------- UART to Arduino Uno ----------------
// NodeMCU D5 (GPIO14) <- [1k series / 2.2k to GND divider] <- Uno TX (Pin 11)
// NodeMCU D6 (GPIO12) -> Uno RX (Pin 10), shared GND
#define UNO_RX_PIN D5 // GPIO14
#define UNO_TX_PIN D6 // GPIO12
SoftwareSerial unoSerial(UNO_RX_PIN, UNO_TX_PIN);

// ---------------- Web Server & NTP ----------------
ESP8266WebServer server(80);
WiFiUDP ntpUDP;
NTPClient timeClient(ntpUDP, "pool.ntp.org", UTC_OFFSET_SECONDS, 60000);

// ---------------- Pill Schedule Model ----------------
struct Med {
  int slot;
  int hour;
  int minute;
  bool afterFood;
  String name;
  String status;
  bool fired;
  unsigned long triggeredAt;
};

const int MAX_MEDS = 8;
Med meds[MAX_MEDS];
int medCount = 0;

String lastUnoMessage = "No message yet";
unsigned long lastWifiCheckMs = 0;
String unoLineBuffer = "";

String formatTime24(int h, int m) {
  char buf[6];
  snprintf(buf, sizeof(buf), "%02d:%02d", h, m);
  return String(buf);
}

String getCurrentTimeString() {
  if (WiFi.status() == WL_CONNECTED) {
    return formatTime24(timeClient.getHours(), timeClient.getMinutes());
  }
  unsigned long secs = millis() / 1000;
  unsigned long mins = (secs / 60) % 60;
  unsigned long hrs = (secs / 3600) % 24;
  char buf[6];
  snprintf(buf, sizeof(buf), "%02lu:%02lu", hrs, mins);
  return String(buf) + " (uptime)";
}

// Fits cleanly after "S1: " on a 16-char LCD row (4 + 12 = 16)
String sanitizePillName(String raw) {
  raw.replace(":", "_");
  raw.replace("\r", "");
  raw.replace("\n", "");
  raw.trim();
  if (raw.length() == 0) raw = "Pill";
  if (raw.length() > 12) raw = raw.substring(0, 12);
  return raw;
}

bool isValidIndex(const String& s, int& outIdx) {
  if (s.length() == 0) return false;
  for (unsigned int i = 0; i < s.length(); i++) {
    if (!isDigit(s.charAt(i))) return false;
  }
  int idx = s.toInt();
  if (idx < 0 || idx >= medCount) return false;
  outIdx = idx;
  return true;
}

void sendDoseCommandToUno(int idx) {
  if (idx < 0 || idx >= medCount) return;

  String cleanName = sanitizePillName(meds[idx].name);
  meds[idx].name = cleanName;
  String foodTag = meds[idx].afterFood ? "AFTER_FOOD" : "BEFORE_FOOD";
  String cmd = "DISPENSE:" + String(meds[idx].slot) + ":" + cleanName + ":" + foodTag;

  unoSerial.println(cmd);
  unoSerial.flush();
  Serial.print("[UART -> UNO] ");
  Serial.println(cmd);

  meds[idx].fired = true;
  meds[idx].triggeredAt = millis();
  meds[idx].status = "Dispensing (" + foodTag + ")";
}

void addDefaultSampleMed() {
  medCount = 1;
  meds[0] = {1, 8, 30, true, "Paracetamol", "Scheduled", false, 0};
}

void connectWiFi() {
  WiFi.mode(WIFI_STA);
  WiFi.setSleepMode(WIFI_NONE_SLEEP);
  WiFi.begin(WIFI_SSID, WIFI_PASS);

  Serial.print("Connecting to Wi-Fi SSID: ");
  Serial.println(WIFI_SSID);

  unsigned long startAttempt = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - startAttempt < 20000UL) {
    delay(500);
    Serial.print(".");
  }
  Serial.println();

  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("Wi-Fi connected!");
    Serial.print("IP Address: ");
    Serial.println(WiFi.localIP());
    timeClient.begin();
    timeClient.update();
    Serial.print("Current Time: ");
    Serial.println(timeClient.getFormattedTime());
  } else {
    Serial.println("Wi-Fi connection timed out. Will keep retrying in background.");
  }
}

void pollUnoSerial() {
  while (unoSerial.available() > 0) {
    char c = (char)unoSerial.read();
    if (c == '\n') {
      unoLineBuffer.trim();
      if (unoLineBuffer.length() > 0) {
        lastUnoMessage = unoLineBuffer;
        Serial.print("[UNO -> ESP] ");
        Serial.println(unoLineBuffer);

        if (unoLineBuffer.indexOf("DOSE_CONFIRMED") >= 0) {
          for (int i = medCount - 1; i >= 0; i--) {
            if (meds[i].fired && meds[i].status.startsWith("Dispensing")) {
              meds[i].status = "Confirmed";
              break;
            }
          }
        }
        unoLineBuffer = "";
      }
    } else if (c != '\r') {
      unoLineBuffer += c;
      if (unoLineBuffer.length() > 120) {
        unoLineBuffer = "";
      }
    }
  }
}

void checkSchedules() {
  if (WiFi.status() == WL_CONNECTED) {
    timeClient.update();
    int nowH = timeClient.getHours();
    int nowM = timeClient.getMinutes();

    for (int i = 0; i < medCount; i++) {
      if (!meds[i].fired && meds[i].hour == nowH && meds[i].minute == nowM) {
        sendDoseCommandToUno(i);
      }
    }
  }

  unsigned long nowMs = millis();
  for (int i = 0; i < medCount; i++) {
    if (meds[i].fired && meds[i].status.startsWith("Dispensing") &&
        (nowMs - meds[i].triggeredAt >= MISSED_MS)) {
      meds[i].status = "Missed";
    }
  }
}

String buildHtmlPage() {
  String rows = "";
  for (int i = 0; i < medCount; i++) {
    String timing = meds[i].afterFood ? "After Food" : "Before Food";
    rows += "<tr>";
    rows += "<td>Slot " + String(meds[i].slot) + "</td>";
    rows += "<td>" + meds[i].name + "</td>";
    rows += "<td>" + formatTime24(meds[i].hour, meds[i].minute) + "</td>";
    rows += "<td>" + timing + "</td>";
    rows += "<td><strong>" + meds[i].status + "</strong></td>";
    rows += "<td><a href='/trigger?idx=" + String(i) + "'><button type='button'>Dispense Now</button></a></td>";
    rows += "</tr>";
  }
  if (medCount == 0) {
    rows = "<tr><td colspan='6'>No schedules added yet.</td></tr>";
  }

  String ipStr = (WiFi.status() == WL_CONNECTED) ? WiFi.localIP().toString() : "Not connected";
  String wifiStr = (WiFi.status() == WL_CONNECTED) ? String(WIFI_SSID) + " (Connected)" : "Disconnected";

  String html = "<!DOCTYPE html><html><head><meta name='viewport' content='width=device-width,initial-scale=1'>";
  html += "<title>Smart Pill Dispenser</title>";
  html += "<style>body{font-family:Arial,sans-serif;max-width:760px;margin:24px auto;padding:0 14px;background:#f7f8fa;color:#1b1f24}";
  html += "h1{margin-bottom:6px}.card{background:#fff;border:1px solid #d8dee4;border-radius:10px;padding:16px;margin-bottom:16px}";
  html += "table{width:100%;border-collapse:collapse}th,td{border-bottom:1px solid #e5e9ef;padding:8px;text-align:left;font-size:14px}";
  html += "input,select,button{padding:8px 10px;margin:4px 4px 4px 0;border-radius:6px;border:1px solid #b8c0c8}";
  html += "button{background:#1f6feb;color:#fff;border:none;cursor:pointer}button:hover{background:#1858be}";
  html += ".muted{color:#57606a;font-size:13px}</style></head><body>";
  html += "<h1>Smart Pill Dispenser Control</h1>";
  html += "<p class='muted'>Wi-Fi: <b>" + wifiStr + "</b> | IP: <b>" + ipStr + "</b> | Time: <b>" + getCurrentTimeString() + "</b></p>";
  html += "<div class='card'><h3>Arduino UART Status</h3><p>Last message from Uno: <b>" + lastUnoMessage + "</b></p></div>";
  html += "<div class='card'><h3>Add Pill Schedule</h3><form action='/add' method='GET'>";
  html += "Slot (1-3): <input type='number' name='slot' min='1' max='3' value='1' required>";
  html += "Pill Name: <input type='text' name='name' placeholder='Paracetamol' maxlength='12' required>";
  html += "Time (HH:MM): <input type='time' name='time' value='09:00' required>";
  html += "Meal: <select name='meal'><option value='0'>Before Food</option><option value='1' selected>After Food</option></select>";
  html += "<button type='submit'>Add Schedule</button></form>";
  html += "<p><a href='/clear'><button type='button'>Clear All</button></a></p></div>";
  html += "<div class='card'><h3>Schedules</h3><table><tr><th>Slot</th><th>Pill</th><th>Time</th><th>Meal</th><th>Status</th><th>Action</th></tr>";
  html += rows + "</table></div></body></html>";
  return html;
}

void handleRoot() {
  server.send(200, "text/html", buildHtmlPage());
}

void handleAdd() {
  if (medCount < MAX_MEDS && server.hasArg("name") && server.hasArg("time")) {
    int slot = server.hasArg("slot") ? server.arg("slot").toInt() : 1;
    if (slot < 1 || slot > 3) slot = 1;

    String rawName = sanitizePillName(server.arg("name"));
    String t = server.arg("time"); // "HH:MM"
    int colonIdx = t.indexOf(':');
    int hr = (colonIdx > 0) ? t.substring(0, colonIdx).toInt() : 8;
    int mn = (colonIdx > 0) ? t.substring(colonIdx + 1).toInt() : 0;
    bool afterFood = server.hasArg("meal") && (server.arg("meal") == "1");

    meds[medCount] = {slot, hr, mn, afterFood, rawName, "Scheduled", false, 0};
    medCount++;
  }
  server.sendHeader("Location", "/");
  server.send(302, "text/plain", "");
}

void handleTrigger() {
  int idx = -1;
  if (server.hasArg("idx") && isValidIndex(server.arg("idx"), idx)) {
    sendDoseCommandToUno(idx);
  }
  server.sendHeader("Location", "/");
  server.send(302, "text/plain", "");
}

void handleClear() {
  medCount = 0;
  server.sendHeader("Location", "/");
  server.send(302, "text/plain", "");
}

void setup() {
  Serial.begin(115200);
  unoSerial.begin(9600);
  delay(200);

  Serial.println();
  Serial.println("=== Smart Pill Dispenser NodeMCU Booting ===");

  addDefaultSampleMed();
  connectWiFi();

  server.on("/", handleRoot);
  server.on("/add", handleAdd);
  server.on("/trigger", handleTrigger);
  server.on("/clear", handleClear);
  server.begin();
  Serial.println("HTTP server started on port 80.");
}

void loop() {
  server.handleClient();
  pollUnoSerial();
  checkSchedules();

  if (WiFi.status() != WL_CONNECTED && (millis() - lastWifiCheckMs >= WIFI_RETRY_INTERVAL_MS)) {
    lastWifiCheckMs = millis();
    connectWiFi();
  }
}