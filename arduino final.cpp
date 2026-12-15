// Smart Pill Dispenser - Arduino Uno
// Library: LiquidCrystal I2C (Frank de Brabander)
// Serial link to NodeMCU via SoftwareSerial: 9600 baud
// Uno Pin 10 (RX) <- NodeMCU D6 (TX)
// Uno Pin 11 (TX) -> 1k/2.2k voltage divider -> NodeMCU D5 (RX), shared GND

#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <SoftwareSerial.h>

LiquidCrystal_I2C lcd(0x27, 16, 2);   // change to 0x3F if LCD stays blank

const byte BUZZER = 8;
const byte BUTTON = 7;
const byte LEDS[3] = {2, 3, 4};
const byte IRS[3]  = {A0, A1, A2};

const byte UNO_RX_PIN = 10;
const byte UNO_TX_PIN = 11;
SoftwareSerial unoLink(UNO_RX_PIN, UNO_TX_PIN);

// Set to true if your IR sensor outputs HIGH when a slot is opened
const bool IR_ACTIVE_HIGH = false;

// Grace window after alarm starts so sensor/button bounce does not auto-dismiss immediately
const unsigned long ALARM_GRACE_MS = 1200UL;

int activeSlot = 0;                  // 0 = idle, 1..3 = active slot
bool afterFood = false;
bool wrongShown = false;
unsigned long alarmStartedAt = 0;
String activePill = "Pill";
String serialBuffer = "";

bool isOpen(int slot) {
  if (slot < 1 || slot > 3) return false;
  int val = digitalRead(IRS[slot - 1]);
  return IR_ACTIVE_HIGH ? (val == HIGH) : (val == LOW);
}

void printPaddedLine(int row, const String& text) {
  lcd.setCursor(0, row);
  String line = text;
  if (line.length() > 16) {
    line = line.substring(0, 16);
  }
  while (line.length() < 16) {
    line += ' ';
  }
  lcd.print(line);
}

void idleScreen() {
  lcd.clear();
  printPaddedLine(0, "Smart Pill Box");
  printPaddedLine(1, "No dose due");
}

void alarmScreen() {
  lcd.clear();
  printPaddedLine(0, "S" + String(activeSlot) + ": " + activePill);
  printPaddedLine(1, afterFood ? "-> AFTER FOOD" : "-> BEFORE FOOD");
}

void beep(int times) {
  for (int i = 0; i < times; i++) {
    digitalWrite(BUZZER, HIGH);
    delay(100);
    digitalWrite(BUZZER, LOW);
    delay(100);
  }
}

void startAlarm(int slot, const String& pillName, bool meal) {
  activeSlot = slot;
  String cleanPill = pillName;
  cleanPill.trim();
  if (cleanPill.length() == 0) cleanPill = "Pill";
  if (cleanPill.length() > 12) cleanPill = cleanPill.substring(0, 12);

  activePill = cleanPill;
  afterFood = meal;
  wrongShown = false;
  alarmStartedAt = millis();

  for (byte i = 0; i < 3; i++) {
    digitalWrite(LEDS[i], (i == (byte)(slot - 1)) ? HIGH : LOW);
  }

  alarmScreen();
  beep(1);
  unoLink.println("STATUS:ALARM_STARTED");
}

void stopAlarm() {
  activeSlot = 0;
  wrongShown = false;
  digitalWrite(BUZZER, LOW);

  for (byte i = 0; i < 3; i++) {
    digitalWrite(LEDS[i], LOW);
  }

  lcd.clear();
  printPaddedLine(0, "Dose Taken!");
  printPaddedLine(1, "Stay healthy");
  unoLink.println("STATUS:DOSE_CONFIRMED");
  delay(1500);
  idleScreen();
}

// Parses: DISPENSE:<slot>:<pill>:<BEFORE_FOOD|AFTER_FOOD>
// Also accepts fallback: SLOT:<slot>,MEAL:<0|1>
void handleCommand(String cmd) {
  cmd.trim();
  if (cmd.length() == 0) return;

  if (cmd.startsWith("DISPENSE:")) {
    int c1 = cmd.indexOf(':');
    int c2 = cmd.indexOf(':', c1 + 1);
    int c3 = cmd.indexOf(':', c2 + 1);

    if (c1 > 0 && c2 > c1 && c3 > c2) {
      int slot = cmd.substring(c1 + 1, c2).toInt();
      String pill = cmd.substring(c2 + 1, c3);
      String mealStr = cmd.substring(c3 + 1);
      mealStr.trim();

      if (slot >= 1 && slot <= 3) {
        bool meal = (mealStr == "AFTER_FOOD" || mealStr == "1");
        startAlarm(slot, pill, meal);
      }
    }
    return;
  }

  int slot = 0, meal = 0;
  if (sscanf(cmd.c_str(), "SLOT:%d,MEAL:%d", &slot, &meal) == 2 && slot >= 1 && slot <= 3) {
    startAlarm(slot, "Pill", meal == 1);
  }
}

void pollSerialLine() {
  while (unoLink.available() > 0) {
    char c = (char)unoLink.read();
    if (c == '\n') {
      handleCommand(serialBuffer);
      serialBuffer = "";
    } else if (c != '\r') {
      serialBuffer += c;
      if (serialBuffer.length() > 120) {
        serialBuffer = "";
      }
    }
  }
}

void setup() {
  Serial.begin(9600);
  unoLink.begin(9600);
  lcd.init();
  lcd.backlight();

  pinMode(BUZZER, OUTPUT);
  digitalWrite(BUZZER, LOW);

  pinMode(BUTTON, INPUT_PULLUP);

  for (byte i = 0; i < 3; i++) {
    pinMode(LEDS[i], OUTPUT);
    digitalWrite(LEDS[i], LOW);
    pinMode(IRS[i], INPUT_PULLUP);
  }

  idleScreen();
}

void loop() {
  pollSerialLine();

  if (!activeSlot) {
    digitalWrite(BUZZER, LOW);
    return;
  }

  // Pulsing alarm tone
  digitalWrite(BUZZER, (millis() % 500) < 100 ? HIGH : LOW);

  // Allow brief grace window after alarm starts so initial sensor/button jitter doesn't dismiss it
  if (millis() - alarmStartedAt >= ALARM_GRACE_MS) {
    // Correct slot opened or button pressed -> confirm dose
    if (isOpen(activeSlot) || digitalRead(BUTTON) == LOW) {
      stopAlarm();
      return;
    }

    // Wrong slot guard
    int wrong = 0;
    for (int s = 1; s <= 3; s++) {
      if (s != activeSlot && isOpen(s)) {
        wrong = s;
        break;
      }
    }

    if (wrong && !wrongShown) {
      wrongShown = true;
      lcd.clear();
      printPaddedLine(0, "WRONG SLOT OPEN!");
      printPaddedLine(1, "OPEN SLOT " + String(activeSlot));
      beep(3);
    } else if (!wrong && wrongShown) {
      wrongShown = false;
      alarmScreen();
    }
  }
}