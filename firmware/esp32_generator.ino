// SPECTER Generator: ESP32-S3 all-in-one UART + USB serial test.
// Compatible with the STM32 firmware that sends MODE V/I/A, SET V/I/A,
// KEEP V/I/A, PING and STOP and expects ACK, SETOK, SETDONE, ALIVE, PONG.
// ESP32 Arduino board: ESP32S3 Dev Module; USB CDC On Boot: Enabled.
// Both Serial Monitors: 115200 baud, Newline (or Both NL & CR).
// ESP32 USB Serial commands:
//   v 1         DC voltage target 1 V (0..9 V)
//   i 10        DC current target 10 mA (0..500 mA)
//   a 100 1     AC 100 Hz, control level 1 (0..32; NOT mA)
//   relay v     Pulse voltage relay for 1.5 s, DAC = 0
//   relay i     Pulse current relay for 1.5 s, DAC = 0
//   relay a     Pulse AC relay for 1.5 s, DAC = 0
//   diag        Test MCP4725 I2C ACK and display pin states
//   status      Print mode, owner, DAC, timeout and GPIO states
//   ping        Send a PONG to STM32 (UART test)
//   stop        All relays off, DAC = 0
//   remote      Stop local test; let STM32 control generator
//
// Actual PCB: RV/RI/RA GPIO7/6/5, MCP4725 I2C GPIO8/9,
// AD9833 DATA/CLK/FSYNC GPIO11/12/13, UART RX44/TX43, button GPIO18.
// The board does NOT populate a digital potentiometer on GPIO10, nor an
// AC amplifier enable on GPIO14. AC amplitude is set by MCP4725 + relay U3.
//
// Relays: one GPIO drives the two corresponding relay-driver channels:
// U1+K1 voltage; U2+K2 DC current; U3+K3 AC current.
// Output limits are nominal DAC setpoints, not guaranteed load readings.
// Do not connect a short circuit; start AC at level 1, DC I at low mA.
 
#include <Arduino.h>
#include <Wire.h>
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
 
static const uint8_t PIN_V = 7;
static const uint8_t PIN_I = 6;
static const uint8_t PIN_A = 5;
static const uint8_t PIN_SDA = 8;
static const uint8_t PIN_SCL = 9;
static const uint8_t PIN_DDS_DATA = 11;
static const uint8_t PIN_DDS_CLK = 12;
static const uint8_t PIN_DDS_FSYNC = 13;
static const uint8_t PIN_USER_BUTTON = 18; // Active LOW: emergency OFF
static const uint8_t PIN_UART_RX = 44;
static const uint8_t PIN_UART_TX = 43;
static const uint8_t DAC_ADDRESS = 0x60;
 
static const uint32_t BAUD = 115200;
static const uint32_t DDS_MCLK_HZ = 25000000UL;
static const uint32_t LINK_TIMEOUT_MS = 1500UL;
static const uint32_t USB_TEST_TIMEOUT_MS = 60000UL;
static const uint32_t USB_CURRENT_TIMEOUT_MS = 30000UL;
static const uint32_t USB_AC_TIMEOUT_MS = 30000UL;
static const uint32_t USB_HIGH_CURRENT_TIMEOUT_MS = 10000UL;
static const uint32_t RELAY_TEST_TIMEOUT_MS = 1500UL;
static const uint32_t DAC_STEP_MS = 5UL;
 
static char mode = '0'; // '0', 'V', 'I', 'A'
static char owner = '-'; // '-' none, 'U' USB console, 'S' STM32
static uint16_t dacActual = 0, dacTarget = 0;
static uint32_t lastRamp = 0, lastKeep = 0, lastUsbSet = 0;
static uint32_t usbTimeout = USB_TEST_TIMEOUT_MS;
static uint32_t acFrequency = 1000;
static uint8_t acLevel = 0;
static uint32_t responseSeq = 0;
static bool donePending = false;
static bool stmLegacy = true; // STM32 firmware uses MODE V, SET V 9000.
static bool wasButtonDown = false;
static bool relayTestActive = false;
 
static char usbLine[96], stmLine[96];
static size_t usbLength = 0, stmLength = 0;
 
bool dacWrite(uint16_t value) {
  if (value > 4095) return false;
  Wire.beginTransmission(DAC_ADDRESS);
  Wire.write((uint8_t)((value >> 8) & 0x0f));
  Wire.write((uint8_t)(value & 0xff));
  return Wire.endTransmission() == 0;
}
 
// AD9833 samples DATA on the falling edge of DDS_CLK.
void ddsWord(uint16_t word) {
  digitalWrite(PIN_DDS_CLK, HIGH);
  digitalWrite(PIN_DDS_FSYNC, LOW);
  delayMicroseconds(2);
  for (uint16_t mask = 0x8000; mask; mask >>= 1) {
    digitalWrite(PIN_DDS_DATA, (word & mask) ? HIGH : LOW);
    delayMicroseconds(2);
    digitalWrite(PIN_DDS_CLK, LOW);
    delayMicroseconds(2);
    digitalWrite(PIN_DDS_CLK, HIGH);
  }
  digitalWrite(PIN_DDS_FSYNC, HIGH);
}
 
void ddsSine(uint32_t hz) {
  const uint32_t tuning = (uint32_t)(((uint64_t)hz * (1ULL << 28) + DDS_MCLK_HZ / 2) / DDS_MCLK_HZ);
  ddsWord(0x2100);                        // B28=1, RESET=1
  ddsWord((uint16_t)(0x4000 | (tuning & 0x3fff)));
  ddsWord((uint16_t)(0x4000 | ((tuning >> 14) & 0x3fff)));
  ddsWord(0xc000);                        // PHASE0=0
  ddsWord(0x2000);                        // RESET=0; sine output
}
 
void allOff() {
  // Disable signal path before changing DAC and DDS state.
  digitalWrite(PIN_V, LOW);
  digitalWrite(PIN_I, LOW);
  digitalWrite(PIN_A, LOW);
  (void)dacWrite(0);
  ddsWord(0x2100);
  mode = '0';
  owner = '-';
  dacActual = 0;
  dacTarget = 0;
  acLevel = 0;
  donePending = false;
  relayTestActive = false;
}
 
uint16_t voltageToDac(uint32_t mV) {
  // Nominal PCB voltage stage gain: Vout ~= 2.8 * DAC V.
  return (uint16_t)(((uint64_t)mV * 4096 + 4620) / 9240);
}
 
uint16_t currentToDac(uint32_t uA) {
  // Nominal analog current-control transfer function.
  return (uint16_t)(((uint64_t)uA * 626 * 4096 + 165000000ULL) / 330000000ULL);
}
 
bool prepareMode(char wantedMode, char requestedOwner) {
  allOff();
  delay(70);                              // Relay break-before-make
  if (digitalRead(PIN_USER_BUTTON) == LOW) {
    Serial.println("ERROR: USER BUTTON HELD (OUTPUT OFF)");
    return false;
  }
  if (!dacWrite(0)) {
    Serial.println("ERROR: MCP4725 NOT RESPONDING AT I2C 0x60");
    return false;
  }
  switch (wantedMode) {
    case 'V': digitalWrite(PIN_V, HIGH); break;
    case 'I': digitalWrite(PIN_I, HIGH); break;
    case 'A': digitalWrite(PIN_A, HIGH); break;
    default: return false;
  }
  delay(65);                              // Contact settling time
  mode = wantedMode;
  owner = requestedOwner;
  if (owner == 'S') lastKeep = millis();
  if (owner == 'U') lastUsbSet = millis();
  return true;
}
 
void setTarget(uint16_t code) {
  dacTarget = code;
  lastRamp = millis();
}
 
void printStatus() {
  Serial.print("STATUS owner="); Serial.print(owner);
  Serial.print(" mode="); Serial.print(mode);
  Serial.print(" DAC="); Serial.print(dacActual);
  Serial.print(" target="); Serial.print(dacTarget);
  Serial.print(" AC_Hz="); Serial.print(acFrequency);
  Serial.print(" AC_level="); Serial.print(acLevel);
  Serial.print(" V_relay="); Serial.print(digitalRead(PIN_V));
  Serial.print(" I_relay="); Serial.print(digitalRead(PIN_I));
  Serial.print(" A_relay="); Serial.print(digitalRead(PIN_A));
  Serial.print(" button="); Serial.print(digitalRead(PIN_USER_BUTTON) == LOW ? "PRESSED" : "released");
  if (owner == 'U') {
    uint32_t elapsed = millis() - lastUsbSet;
    Serial.print(" autooff_ms=");
    Serial.print(elapsed < usbTimeout ? usbTimeout - elapsed : 0);
  }
  Serial.println();
}
 
void printDiagnostic() {
  Wire.beginTransmission(DAC_ADDRESS);
  const uint8_t error = Wire.endTransmission();
  Serial.print("DIAG MCP4725 at 0x60: ");
  Serial.println(error == 0 ? "ACK (I2C responding)" : "NO ACK - check 3.3V/I2C/DAC");
  Serial.println("DIAG AD9833: write-only; no software readback possible");
  Serial.println("DIAG J4: measure -12V / GND / +12V; J1: GND / +5V");
  Serial.println("DIAG J5: pin1=PROBE_OUT; pin2=GND");
  printStatus();
}
 
bool usbMayControl() {
  if (owner == 'S') {
    Serial.println("BUSY: STM32 owns generator. Send 0 on STM32 monitor first.");
    return false;
  }
  return true;
}
 
bool parseDecimal(const char *text, double &value) {
  while (*text && isspace((unsigned char)*text)) ++text;
  char *end = nullptr;
  value = strtod(text, &end);
  if (end == text || !isfinite(value)) return false;
  while (*end && isspace((unsigned char)*end)) ++end;
  return *end == 0;
}
 
void usbCommand(char *line) {
  for (char *p = line; *p; ++p) *p = (char)tolower((unsigned char)*p);
  while (*line == ' ' || *line == '\t') ++line;
  if (!strcmp(line, "stop") || !strcmp(line, "0")) {
    allOff(); Serial.println("STOPPED: all six mode/output relays OFF"); return;
  }
  if (!strcmp(line, "status") || !strcmp(line, "s")) { printStatus(); return; }
  if (!strcmp(line, "diag")) { printDiagnostic(); return; }
  if (!strcmp(line, "ping") || !strcmp(line, "p")) {
    Serial0.println("PONG");
    Serial.println("UART -> STM32: PONG (check STM32 monitor for ESP32 PONG)"); return;
  }
  if (!strcmp(line, "remote")) {
    if (owner == 'S') {
      Serial.println("REMOTE: STM32 already has control"); return;
    }
    allOff();
    Serial.println("REMOTE MODE: STM32 may control the generator again"); return;
  }
  if (!strcmp(line, "help") || !strcmp(line, "?")) {
    Serial.println("v 1 | i 10 | a 100 1 | relay v/i/a | diag | status | stop | ping | remote");
    Serial.println("V in volts (0..9); I in mA (0..500); A = Hz (100..50000) then DAC level (0..32, NOT mA)");
    Serial.println("Manual USB tests auto-stop; 'remote' returns to STM32 control.");
    return;
  }
 
  if (!strncmp(line, "relay ", 6)) {
    if (!usbMayControl()) return;
    const char which = (char)toupper((unsigned char)line[6]);
    if (line[7] != 0 || (which != 'V' && which != 'I' && which != 'A')) {
      Serial.println("ERROR: use relay v / relay i / relay a"); return;
    }
    if (!prepareMode(which, 'U')) return;
    usbTimeout = RELAY_TEST_TIMEOUT_MS;
    relayTestActive = true;
    Serial.print("RELAY TEST "); Serial.print(which);
    Serial.println(" ON for 1.5 seconds; DAC=0; then automatic STOP");
    return;
  }
 
  if ((line[0] == 'v' || line[0] == 'i') && isspace((unsigned char)line[1])) {
    if (!usbMayControl()) return;
    double requested = 0.0;
    if (!parseDecimal(line + 2, requested) || requested < 0 ||
        requested > (line[0] == 'v' ? 9.0 : 500.0)) {
      Serial.println("ERROR: v 0..9 or i 0..500 (mA)"); return;
    }
    uint32_t milliunits = (uint32_t)lround(requested * 1000.0);
    char wantedMode = (line[0] == 'v') ? 'V' : 'I';
    if (!prepareMode(wantedMode, 'U')) return;
    uint16_t code = wantedMode == 'V' ? voltageToDac(milliunits) : currentToDac(milliunits);
    if (code > 4095) { allOff(); Serial.println("ERROR: DAC RANGE"); return; }
    usbTimeout = (wantedMode == 'I')
                     ? ((requested > 100.0) ? USB_HIGH_CURRENT_TIMEOUT_MS : USB_CURRENT_TIMEOUT_MS)
                     : USB_TEST_TIMEOUT_MS;
    setTarget(code);
    Serial.print("TEST "); Serial.print(wantedMode); Serial.print(" requested=");
    Serial.print(requested);
    Serial.print(wantedMode == 'V' ? " V" : " mA");
    Serial.print(" DAC_target="); Serial.print(code);
    Serial.print(" auto-off in "); Serial.print(usbTimeout / 1000);
    Serial.println(" seconds. Check J5 with meter (current needs a rated load).");
    return;
  }
  if (line[0] == 'a' && isspace((unsigned char)line[1])) {
    if (!usbMayControl()) return;
    unsigned long freq = 0, level = 0;
    char extra = 0;
    if (sscanf(line + 2, "%lu %lu %c", &freq, &level, &extra) != 2 ||
        freq < 100 || freq > 50000 || level > 32) {
      Serial.println("ERROR: a <frequency_Hz 100..50000> <DAC_level 0..32>"); return;
    }
    if (!prepareMode('A', 'U')) return;
    acFrequency = (uint32_t)freq;
    acLevel = (uint8_t)level;
    usbTimeout = USB_AC_TIMEOUT_MS;
    ddsSine(acFrequency);
    setTarget((uint16_t)(((uint32_t)acLevel * 4095UL) / 32UL));
    Serial.print("TEST AC frequency="); Serial.print(acFrequency);
    Serial.print(" Hz, DAC_level="); Serial.print(acLevel);
    Serial.println("/32; auto-off in 30 seconds. Test J5 with oscilloscope.");
    return;
  }
  Serial.println("UNKNOWN COMMAND. Type help. Example: v 9");
}
 
void stmReply(const char *s) { Serial0.println(s); Serial.print("STM32 <- "); Serial.println(s); }
 
void stmCommand(const char *line) {
  if (strncmp(line, "KEEP ", 5) != 0) {
    Serial.print("STM32 -> "); Serial.println(line);
  }
  if (!strcmp(line, "PING")) { stmReply("PONG"); return; }
  if (!strcmp(line, "PONG")) { Serial.println("STM32 PONG"); return; }
  if (!strcmp(line, "STOP")) { allOff(); stmReply("ACK 0"); return; }
  if (!strcmp(line, "REMOTE")) { allOff(); stmReply("ACK REMOTE"); return; }
  if (!strncmp(line, "KEEP ", 5)) {
    if (owner == 'S' && mode == line[5] && line[6] == 0) {
      lastKeep = millis(); char ack[20]; snprintf(ack, sizeof(ack), "ALIVE %c", mode); stmReply(ack);
    }
    return;
  }
  char wanted = 0, extra = 0;
  unsigned long seq = 0, val = 0, val2 = 0;
  // Old STM32: MODE V / New STM32: MODE V 123
  const int modeItems = sscanf(line, "MODE %c %lu %c", &wanted, &seq, &extra);
  if (modeItems == 1 || modeItems == 2) {
    if (wanted != 'V' && wanted != 'I' && wanted != 'A') {
      stmReply("ERR MODE"); return;
    }
    // Raspberry Pi / STM32 is master: pre-empt an ongoing USB bench test.
    if (owner == 'U') Serial.println("USB test interrupted by STM32 command");
    if (!prepareMode(wanted, 'S')) { stmReply("ERR RELAY_OR_DAC"); return; }
    stmLegacy = (modeItems == 1);
    char ack[40];
    if (stmLegacy) snprintf(ack, sizeof(ack), "ACK %c", wanted);
    else snprintf(ack, sizeof(ack), "ACK %c %lu", wanted, seq);
    stmReply(ack);
    return;
  }
  // No direct STM32 SET may change a USB-owned mode.
  if (owner == 'U') { stmReply("ERR USB_TEST_ACTIVE"); return; }
  // Old STM32: SET A 1000 1 / New STM32: SET A 1000 1 123
  const int acItems = sscanf(line, "SET A %lu %lu %lu %c", &val, &val2, &seq, &extra);
  if (acItems == 2 || acItems == 3) {
    if (owner != 'S' || mode != 'A' || (acItems == 2) != stmLegacy ||
        val < 100 || val > 50000 || val2 > 32) {
      stmReply("ERR AC_RANGE_OR_MODE"); return;
    }
    ddsSine((uint32_t)val); acFrequency = val; acLevel = (uint8_t)val2;
    setTarget((uint16_t)(val2 * 4095UL / 32UL));
    responseSeq = seq; donePending = true;
    char ack[48];
    if (stmLegacy) snprintf(ack, sizeof(ack), "SETOK A %lu %lu", val, val2);
    else snprintf(ack, sizeof(ack), "SETOK %lu", seq);
    stmReply(ack);
    return;
  }
  // Old STM32: SET V 9000 / New STM32: SET V 9000 123
  const int dcItems = sscanf(line, "SET %c %lu %lu %c", &wanted, &val, &seq, &extra);
  if (dcItems == 2 || dcItems == 3) {
    if (owner != 'S' || wanted != mode ||
        (dcItems == 2) != stmLegacy ||
        (wanted != 'V' && wanted != 'I') ||
        (wanted == 'V' && val > 9000) || (wanted == 'I' && val > 500000)) {
      stmReply("ERR SET_RANGE_OR_MODE"); return;
    }
    setTarget(wanted == 'V' ? voltageToDac(val) : currentToDac(val));
    responseSeq = seq; donePending = true;
    char ack[48];
    if (stmLegacy) snprintf(ack, sizeof(ack), "SETOK %c %lu", wanted, val);
    else snprintf(ack, sizeof(ack), "SETOK %lu", seq);
    stmReply(ack);
    return;
  }
  stmReply("ERR UNKNOWN_COMMAND");
}
 
void readSerialLines(Stream &port, char *buffer, size_t &length,
                     size_t capacity, void (*handler)(char *)) {
  while (port.available()) {
    int v = port.read();
    if (v < 0) break;
    char c = (char)v;
    if (c == '\n' || c == '\r') {
      if (length) { buffer[length] = 0; handler(buffer); length = 0; }
    } else if (length < capacity - 1) {
      buffer[length++] = c;
    } else {
      length = 0;
    }
  }
}
 
void usbLineHandler(char *line) { usbCommand(line); }
void stmLineHandler(char *line) { stmCommand(line); }
 
void setup() {
  // Preload inactive relay states before switching GPIOs to OUTPUT.
  const uint8_t relayPins[] = {PIN_V, PIN_I, PIN_A};
  for (uint8_t p : relayPins) { digitalWrite(p, LOW); pinMode(p, OUTPUT); }
  digitalWrite(PIN_DDS_FSYNC, HIGH); pinMode(PIN_DDS_FSYNC, OUTPUT);
  digitalWrite(PIN_DDS_CLK, HIGH); pinMode(PIN_DDS_CLK, OUTPUT);
  digitalWrite(PIN_DDS_DATA, LOW); pinMode(PIN_DDS_DATA, OUTPUT);
  pinMode(PIN_USER_BUTTON, INPUT_PULLUP);
  Serial.begin(BAUD);
  Serial0.begin(BAUD, SERIAL_8N1, PIN_UART_RX, PIN_UART_TX);
  Wire.begin(PIN_SDA, PIN_SCL, 100000);
  Wire.setTimeOut(30);
  allOff();
  Serial.println("SPECTER ESP32-S3 GENERATOR TEST READY");
  Serial.println("Commands: v 1 | i 10 | a 100 1 | relay v/i/a | diag | status | stop | ping | remote");
  Serial.println("USB tests auto-stop: voltage 60s, current 30s, AC 30s, current >100mA 10s, relay 1.5s.");
  if (!dacWrite(0)) Serial.println("WARNING: MCP4725 DAC not responding at I2C address 0x60");
}
 
void loop() {
  readSerialLines(Serial, usbLine, usbLength, sizeof(usbLine), usbLineHandler);
  readSerialLines(Serial0, stmLine, stmLength, sizeof(stmLine), stmLineHandler);
 
  bool held = digitalRead(PIN_USER_BUTTON) == LOW;
  if (held && !wasButtonDown) {
    allOff(); Serial.println("STOP: GPIO18 button pressed"); stmReply("ESTOP");
  }
  wasButtonDown = held;
  if (held || mode == '0') return;
 
  if (owner == 'S' && millis() - lastKeep > LINK_TIMEOUT_MS) {
    allOff(); stmReply("ERR LINK_TIMEOUT"); return;
  }
  if (owner == 'U' && millis() - lastUsbSet >= usbTimeout) {
    const bool wasRelayTest = relayTestActive;
    allOff();
    Serial.println(wasRelayTest ? "RELAY TEST COMPLETE: all outputs off" : "AUTO STOP: USB test time expired; enter command again");
    return;
  }
 
  if (millis() - lastRamp >= DAC_STEP_MS) {
    lastRamp = millis();
    if (dacActual != dacTarget) {
      if (dacActual < dacTarget) {
        dacActual = ((uint32_t)dacTarget - dacActual > 32) ? dacActual + 32 : dacTarget;
      } else {
        dacActual = (dacActual - dacTarget > 32) ? dacActual - 32 : dacTarget;
      }
      if (!dacWrite(dacActual)) {
        allOff(); Serial.println("ERROR: DAC WRITE FAILED; ALL OFF");
        stmReply("ERR DAC_WRITE"); return;
      }
    }
    if (donePending && dacActual == dacTarget) {
      donePending = false;
      char ack[30];
      if (stmLegacy) snprintf(ack, sizeof(ack), "SETDONE %c", mode);
      else snprintf(ack, sizeof(ack), "DONE %lu", (unsigned long)responseSeq);
      stmReply(ack);
    }
  }
}
