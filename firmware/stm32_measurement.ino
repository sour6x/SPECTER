#include <Arduino.h>
#include <Serial.h>
#include <SPI.h>
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
 
// ==================== UART ====================
 
// Constructor order: RX, TX
Uart generatorLink(PA3, PA2);
Uart piLink(PC11, PC10);
 
const uint32_t BAUD = 115200;
 
// ==================== RELAYS ====================
 
const pin_size_t RELAY_V = PB0;
const pin_size_t RELAY_I = PB1;
const pin_size_t RELAY_A = PB2;
 
// ==================== MULTIPLEXER ====================
 
const pin_size_t MUX_A0 = PB3;
const pin_size_t MUX_A1 = PB4;
const pin_size_t MUX_EN = PB5;
 
// ==================== ADC ====================
 
const pin_size_t ADC_CNV = PA8;
 
const SPISettings ADC_SPI(
  12000000,
  MSBFIRST,
  SPI_MODE0
);
 
// Actual PCB: REF5040AIDR is a nominal 4.096 V reference, NOT 4.000 V.
// R60/R61 = 20k/20k create a nominal 2.048 V VMID.
// R2/R6 and R3/R4 implement the nominal 0.2 V/V difference amplifier.
// Observed ADC counts decrease as the applied positive test voltage
// increases, so the default slope is set to -0.2 V/V for this probe orientation.
// A two-point calibration via vzero + vcal <DMM-volts> removes uncertainty.
const float ADC_REF_VOLTS = 4.096f;
 
const float VOLTAGE_DEFAULT_ZERO_ADC_V = 2.048f;
const float VOLTAGE_DEFAULT_SLOPE = -0.200f;
 
float voltageZeroAdcV = VOLTAGE_DEFAULT_ZERO_ADC_V;
float voltageSlopeAdcVPerV = VOLTAGE_DEFAULT_SLOPE;
bool voltageZeroCaptured = false;
bool voltageGainCalibrated = false;
 
const float CURRENT_ZERO_VOLTS = 2.5f;
const float CURRENT_SHUNT_OHMS = 0.050f;
const float CURRENT_AMP_GAIN = 50.0f;
 
// ==================== TIMING ====================
 
const uint32_t MODE_ACK_MS = 1000;
const uint32_t HEARTBEAT_MS = 300;
const uint32_t LINK_LOSS_MS = 1200;
 
const uint32_t MEASURE_EVERY_MS = 500;
 
const uint16_t DC_SAMPLE_COUNT = 128;
const uint16_t AC_SAMPLE_COUNT = 512;
 
// ==================== STATE ====================
 
char activeMode = '0';
char pendingMode = '0';
 
uint32_t pendingAt = 0;
uint32_t lastKeep = 0;
uint32_t lastAlive = 0;
 
uint32_t requestedMv = 0;
uint32_t requestedUa = 0;
uint32_t requestedHz = 1000;
uint32_t requestedAcStep = 0;
 
bool sourceReady = false;
 
uint32_t lastMeasurement = 0;
 
// ADC statistics
uint32_t adcMean = 0;
 
uint16_t adcMin = 65535;
uint16_t adcMax = 0;
 
float adcRmsCodes = 0.0f;
 
uint32_t adcSampleRate = 0;
 
// Serial buffers
char usbLine[80];
char piLine[80];
char espLine[80];
 
size_t usbLen = 0;
size_t piLen = 0;
size_t espLen = 0;
 
 
// ==================== REPORTING ====================
 
void report(const char *message) {
 
  Serial.println(message);
 
  piLink.println(message);
}
 
void stopAll(const char *reason);
 
 
// ==================== RELAY CONTROL ====================
 
void measurementOff() {
 
  digitalWrite(MUX_EN, LOW);
 
  digitalWrite(RELAY_V, LOW);
  digitalWrite(RELAY_I, LOW);
  digitalWrite(RELAY_A, LOW);
 
  digitalWrite(MUX_A0, LOW);
  digitalWrite(MUX_A1, LOW);
 
  activeMode = '0';
 
  sourceReady = false;
}
 
 
// ==================== ADC FUNCTIONS ====================
 
// MCP33131-10 ADC conversion
uint16_t readAdcOnce() {
 
  // Start conversion
  digitalWrite(ADC_CNV, HIGH);
 
  delayMicroseconds(2);
 
  // Finish conversion and enter readout
  digitalWrite(ADC_CNV, LOW);
 
  delayMicroseconds(1);
 
  // Read 16-bit ADC output
  uint16_t code = SPI.transfer16(0);
 
  // Acquisition delay
  delayMicroseconds(2);
 
  return code;
}
 
 
// Acquire multiple ADC samples
void acquireMeasurement() {
 
  const uint16_t sampleCount =
    (activeMode == 'A')
    ? AC_SAMPLE_COUNT
    : DC_SAMPLE_COUNT;
 
  uint64_t total = 0;
  uint64_t squares = 0;
 
  adcMin = 65535;
  adcMax = 0;
 
  SPI.beginTransaction(ADC_SPI);
 
  const uint32_t started = micros();
 
  for (
    uint16_t i = 0;
    i < sampleCount;
    ++i
  ) {
 
    uint16_t raw = readAdcOnce();
 
    total += raw;
 
    squares +=
      (uint32_t)raw * (uint32_t)raw;
 
    if (raw < adcMin) {
      adcMin = raw;
    }
 
    if (raw > adcMax) {
      adcMax = raw;
    }
  }
 
  const uint32_t elapsed =
    micros() - started;
 
  SPI.endTransaction();
 
  // Calculate mean
  const double mean =
    (double)total / sampleCount;
 
  // Calculate mean square
  const double meanSquare =
    (double)squares / sampleCount;
 
  // Calculate AC variance
  const double variance =
    meanSquare - mean * mean;
 
  adcMean =
    (uint32_t)(mean + 0.5);
 
  adcRmsCodes =
    (float)sqrt(
      variance > 0.0 ? variance : 0.0
    );
 
  // Actual sampling rate
  adcSampleRate = elapsed
    ? (uint32_t)(
        ((uint64_t)sampleCount * 1000000ULL)
        / elapsed
      )
    : 0;
}
 
 
// ==================== MEASUREMENT OUTPUT ====================
 
void printMeasurement(Print &port) {
 
  // Convert ADC code to voltage
  const float adcVolts =
    ((float)adcMean * ADC_REF_VOLTS)
    / 65536.0f;
 
  port.print("MEASURE ");
 
  port.print(activeMode);
 
  port.print(" | ");
 
  // ==================== DC VOLTAGE ====================
 
  if (activeMode == 'V') {
 
    // Signed volts. Negative slope accounts for the probe wiring polarity
    // observed during initial voltage testing (positive 5 V input).
    // The slope and zero can be replaced with measured DMM calibration.
    const float measuredVoltage =
      (adcVolts - voltageZeroAdcV)
      / voltageSlopeAdcVPerV;
 
    const float requestedVoltage =
      requestedMv / 1000.0f;
 
    const float error =
      measuredVoltage - requestedVoltage;
 
    port.print("Requested: ");
    port.print(requestedVoltage, 3);
    port.print(" V");
 
    port.print(" | Measured: ");
    port.print(measuredVoltage, 3);
    port.print(" V");
 
    port.print(" | Error: ");
    port.print(error, 3);
    port.print(" V");
 
    port.print(" | ADC volts: ");
    port.print(adcVolts, 5);
 
    port.print(" | V-cal: ");
    port.print(voltageGainCalibrated ? "2-point" : "nominal");
  }
 
  // ==================== DC CURRENT ====================
 
  else if (activeMode == 'I') {
 
    const float measuredCurrent =
      (
        (adcVolts - CURRENT_ZERO_VOLTS)
        /
        (
          CURRENT_SHUNT_OHMS
          * CURRENT_AMP_GAIN
        )
      ) * 1000.0f;
 
    const float requestedCurrent =
      requestedUa / 1000.0f;
 
    const float error =
      measuredCurrent - requestedCurrent;
 
    port.print("Requested: ");
    port.print(requestedCurrent, 2);
    port.print(" mA");
 
    port.print(" | Measured: ");
    port.print(measuredCurrent, 2);
    port.print(" mA");
 
    port.print(" | Error: ");
    port.print(error, 2);
    port.print(" mA");
  }
 
  // ==================== AC CURRENT ====================
 
  else if (activeMode == 'A') {
 
    const float acAdcRmsVolts =
      adcRmsCodes
      * ADC_REF_VOLTS
      / 65536.0f;
 
    port.print("Frequency: ");
    port.print(requestedHz);
    port.print(" Hz");
 
    port.print(" | Pot Step: ");
    port.print(requestedAcStep);
 
    port.print(" | ADC RMS: ");
    port.print(acAdcRmsVolts, 4);
    port.print(" V");
 
    port.print(" | AC mA: CALIBRATION REQUIRED");
 
    if (
      adcSampleRate <
      requestedHz * 10UL
    ) {
 
      port.print(" | ALIAS RISK");
    }
  }
 
  // ==================== RAW ADC ====================
 
  port.print(" | ADC: ");
  port.print(adcMean);
 
  port.print(" | Range: ");
  port.print(adcMin);
 
  port.print("..");
  port.print(adcMax);
 
  port.print(" | Sample Rate: ");
  port.print(adcSampleRate);
 
  port.println(" samples/s");
}
 
 
// Perform measurement every 500 ms
void serviceMeasurement(uint32_t now) {
 
  if (!sourceReady) {
    return;
  }
 
  if (activeMode == '0') {
    return;
  }
 
  if (
    now - lastMeasurement <
    MEASURE_EVERY_MS
  ) {
    return;
  }
 
  lastMeasurement = now;
 
  acquireMeasurement();
 
  // ADC saturation detection
  if (
    adcMin < 8 ||
    adcMax > 65527
  ) {
 
    stopAll(
      "ERROR: ADC SATURATED / DISCONNECTED; "
      "BOTH BOARDS OFF"
    );
 
    return;
  }
 
  // Send measurement to USB
  printMeasurement(Serial);
 
  // Send measurement to Raspberry Pi
  printMeasurement(piLink);
}
 
 
// ==================== STOP ====================
 
void stopAll(const char *reason) {
 
  measurementOff();
 
  pendingMode = '0';
 
  generatorLink.println("STOP");
 
  report(reason);
}
 
 
// ==================== MODE REQUEST ====================
 
void requestMode(char mode) {
 
  measurementOff();
 
  pendingMode = mode;
 
  pendingAt = millis();
 
  generatorLink.println("STOP");
 
  delay(30);
 
  generatorLink.print("MODE ");
  generatorLink.println(mode);
 
  char message[64];
 
  snprintf(
    message,
    sizeof(message),
    "REQUEST MODE %c",
    mode
  );
 
  report(message);
}
 
 
// Activate STM32 measurement relay
void turnOnMeasurement(char mode) {
 
  measurementOff();
 
  // TMUX1204:
  // Voltage = S1 = 00
  // DC current = S2 = 01
  // AC current = S3 = 10
 
  if (mode == 'I') {
    digitalWrite(MUX_A0, HIGH);
  }
 
  if (mode == 'A') {
    digitalWrite(MUX_A1, HIGH);
  }
 
  delay(10);
 
  digitalWrite(MUX_EN, HIGH);
 
  if (mode == 'V') {
    digitalWrite(RELAY_V, HIGH);
  }
 
  if (mode == 'I') {
    digitalWrite(RELAY_I, HIGH);
  }
 
  if (mode == 'A') {
    digitalWrite(RELAY_A, HIGH);
  }
 
  activeMode = mode;
 
  lastAlive = millis();
 
  lastKeep =
    millis() - HEARTBEAT_MS;
}
 
 
// ==================== SETPOINT REQUEST ====================
 
void sendSetpoint(char mode) {
 
  if (mode == 'V') {
 
    generatorLink.print("SET V ");
    generatorLink.println(requestedMv);
 
  } else if (mode == 'I') {
 
    generatorLink.print("SET I ");
    generatorLink.println(requestedUa);
 
  } else if (mode == 'A') {
 
    generatorLink.print("SET A ");
 
    generatorLink.print(requestedHz);
 
    generatorLink.print(' ');
 
    generatorLink.println(requestedAcStep);
  }
 
  report(
    "SETPOINT SENT TO ESP32; "
    "WAITING FOR SETOK/SETDONE"
  );
}
 
 
// ==================== ESP32 RESPONSES ====================
 
void onEspLine(const char *line) {
 
  if (strcmp(line, "PONG") == 0) {
 
    report("ESP32 PONG");
    return;
  }
 
  if (strncmp(line, "ACK ", 4) == 0) {
 
    char mode = line[4];
 
    if (
      mode == pendingMode &&
      (
        mode == 'V' ||
        mode == 'I' ||
        mode == 'A'
      )
    ) {
 
      pendingMode = '0';
 
      turnOnMeasurement(mode);
 
      report(
        "GENERATOR ACKED; "
        "STM32 MEASUREMENT RELAY ON"
      );
 
      delay(30);
 
      sendSetpoint(mode);
    }
 
    return;
  }
 
  // Heartbeat
  if (strncmp(line, "ALIVE ", 6) == 0) {
 
    if (
      activeMode != '0' &&
      line[6] == activeMode
    ) {
 
      lastAlive = millis();
    }
 
    return;
  }
 
  // Error handling
  if (strncmp(line, "ERR", 3) == 0) {
 
    char message[100];
 
    snprintf(
      message,
      sizeof(message),
      "ESP32 %s - STOPPING",
      line
    );
 
    stopAll(message);
    return;
  }
 
  // Setpoint ramp completed
  if (strncmp(line, "SETDONE", 7) == 0) {
 
    sourceReady = true;
 
    lastMeasurement =
      millis() - MEASURE_EVERY_MS;
 
    report(line);
    return;
  }
 
  // Setpoint accepted
  if (strncmp(line, "SETOK", 5) == 0) {
 
    report(line);
    return;
  }
 
  report(line);
}
 
 
// ==================== COMMAND PARSING ====================
 
bool parseNumber(
  const char *text,
  double &value
) {
 
  while (*text == ' ') {
    ++text;
  }
 
  char *end;
 
  value = strtod(text, &end);
 
  if (end == text) {
    return false;
  }
 
  while (*end == ' ') {
    ++end;
  }
 
  return *end == '\0';
}
 
 
bool parseAc(
  const char *text,
  uint32_t &hz,
  uint32_t &step
) {
 
  while (*text == ' ') {
    ++text;
  }
 
  if (!isdigit((unsigned char)*text)) {
    return false;
  }
 
  char *end;
 
  unsigned long h =
    strtoul(text, &end, 10);
 
  while (*end == ' ') {
    ++end;
  }
 
  if (!isdigit((unsigned char)*end)) {
    return false;
  }
 
  unsigned long s =
    strtoul(end, &end, 10);
 
  while (*end == ' ') {
    ++end;
  }
 
  if (*end != '\0') {
    return false;
  }
 
  hz = h;
  step = s;
 
  return true;
}
 
 
// ==================== VOLTAGE CALIBRATION ====================
// Calibration is held in RAM. It is deliberately NOT written to flash:
// background flash erases would be risky during measurement and may
// interfere with the bootloader/reprogramming path.
void printVoltageCalibration(Print &port) {
  port.print("V-CAL | ADC reference: ");
  port.print(ADC_REF_VOLTS, 3);
  port.print(" V | zero ADC: ");
  port.print(voltageZeroAdcV, 6);
  port.print(" V | slope: ");
  port.print(voltageSlopeAdcVPerV, 6);
  port.print(" ADC V / input V | calibrated: ");
  port.println(voltageGainCalibrated ? "YES" : "NO (nominal)");
}
 
void publishVoltageCalibration() {
  printVoltageCalibration(Serial);
  printVoltageCalibration(piLink);
}
 
void resetVoltageCalibration() {
  voltageZeroAdcV = VOLTAGE_DEFAULT_ZERO_ADC_V;
  voltageSlopeAdcVPerV = VOLTAGE_DEFAULT_SLOPE;
  voltageZeroCaptured = false;
  voltageGainCalibrated = false;
}
 
 
// Commands from PC or Raspberry Pi
void onConsoleLine(const char *line) {
 
  while (*line == ' ') {
    ++line;
  }
 
  // Read the current calibration. Available even with output OFF.
  if (strcmp(line, "vcal?") == 0) {
    publishVoltageCalibration();
    return;
  }
 
  // Restore known nominal constants (without needing another flash).
  if (strcmp(line, "vreset") == 0) {
    resetVoltageCalibration();
    report("V-CAL: NOMINAL CONSTANTS RESTORED");
    publishVoltageCalibration();
    return;
  }
 
  // Step 1: enter v 0, wait for SETDONE V, confirm DMM is 0 V,
  // then send vzero to measure the actual ADC zero point.
  if (strcmp(line, "vzero") == 0) {
    if (activeMode != 'V' || !sourceReady || requestedMv != 0) {
      report("ERR VZERO: FIRST SEND v 0, WAIT FOR SETDONE V, THEN CONFIRM 0 V WITH DMM");
      return;
    }
    acquireMeasurement();
    if (adcMin < 8 || adcMax > 65527) {
      report("ERR VZERO: ADC SATURATED");
      return;
    }
    voltageZeroAdcV = (float)adcMean * ADC_REF_VOLTS / 65536.0f;
    voltageZeroCaptured = true;
    voltageGainCalibrated = false;
    voltageSlopeAdcVPerV = VOLTAGE_DEFAULT_SLOPE;
    report("V-CAL ZERO CAPTURED; NEXT APPLY A STABLE VOLTAGE AND SEND vcal <DMM-volts>");
    publishVoltageCalibration();
    return;
  }
 
  // Step 2: after v 5, read a DIFFERENT meter physically connected
  // across the same measurement terminals. Enter that REAL value:
  // vcal 4.97 (not automatically the 5 V requested setpoint).
  if (strncmp(line, "vcal ", 5) == 0) {
    double actualVolts = 0.0;
    if (!parseNumber(line + 5, actualVolts) ||
        !isfinite(actualVolts) ||
        actualVolts < 0.2 || actualVolts > 9.0) {
      report("ERR VCAL: USE vcal <DMM_VOLTS>, 0.2..9.0 V");
      return;
    }
    if (!voltageZeroCaptured || activeMode != 'V' || !sourceReady) {
      report("ERR VCAL: FIRST COMPLETE v 0 + vzero, THEN SELECT VOLTAGE MODE");
      return;
    }
    acquireMeasurement();
    if (adcMin < 8 || adcMax > 65527) {
      report("ERR VCAL: ADC SATURATED");
      return;
    }
    const float adcAtReference = (float)adcMean * ADC_REF_VOLTS / 65536.0f;
    const float candidateSlope =
      (adcAtReference - voltageZeroAdcV) / (float)actualVolts;
    if (!isfinite(candidateSlope) ||
        fabsf(candidateSlope) < 0.10f || fabsf(candidateSlope) > 0.30f) {
      report("ERR VCAL: UNEXPECTED GAIN; CHECK PROBE POLARITY, MODE AND DMM WIRING");
      return;
    }
    voltageSlopeAdcVPerV = candidateSlope;
    voltageGainCalibrated = true;
    report("V-CAL 2-POINT CALIBRATION APPLIED IN RAM");
    publishVoltageCalibration();
    return;
  }
 
  char command =
    (char)tolower((unsigned char)line[0]);
 
  // STOP
  if (
    (command == '0' || command == 's') &&
    line[1] == '\0'
  ) {
 
    stopAll(
      "STOP: ALL GENERATOR AND "
      "MEASUREMENT RELAYS OFF"
    );
 
    return;
  }
 
  // PING
  if (
    command == 'p' &&
    line[1] == '\0'
  ) {
 
    generatorLink.println("PING");
 
    report("PING SENT");
    return;
  }
 
  // HELP
  if (command == '?') {
 
    report(
      "v 1.50 (V) | i 25.00 (mA) | "
      "a 1000 8 (Hz, AC POT STEP)"
    );
 
    report(
      "AC STEP IS NOT CALIBRATED TO mA; "
      "0=OFF; p=PING"
    );
 
    report(
      "VOLTAGE TUNING: v 0 -> vzero -> v 5 -> vcal <ACTUAL DMM VOLTS>; "
      "vcal?=STATUS; vreset=DEFAULT"
    );
 
    return;
  }
 
  // DC VOLTAGE / CURRENT
  if (
    (command == 'v' || command == 'i') &&
    line[1] == ' '
  ) {
 
    double amount;
 
    if (!parseNumber(line + 2, amount)) {
 
      report("ERR BAD NUMBER");
      return;
    }
 
    if (command == 'v') {
 
      if (
        !(amount >= 0.0 && amount <= 9.0)
      ) {
 
        report(
          "ERR VOLTAGE RANGE: "
          "0.00 TO 9.00 V"
        );
 
        return;
      }
 
      requestedMv =
        (uint32_t)(amount * 1000.0 + 0.5);
 
      requestMode('V');
 
    } else {
 
      if (
        !(amount >= 0.0 && amount <= 500.0)
      ) {
 
        report(
          "ERR CURRENT RANGE: "
          "0.00 TO 500.00 mA"
        );
 
        return;
      }
 
      requestedUa =
        (uint32_t)(amount * 1000.0 + 0.5);
 
      requestMode('I');
    }
 
    return;
  }
 
  // AC
  if (
    command == 'a' &&
    line[1] == ' '
  ) {
 
    uint32_t hz;
    uint32_t step;
 
    if (
      !parseAc(line + 2, hz, step) ||
      hz < 100 ||
      hz > 50000 ||
      step > 32
    ) {
 
      report(
        "ERR AC: USE "
        "a <100..50000 Hz> <0..32 STEP>"
      );
 
      return;
    }
 
    requestedHz = hz;
    requestedAcStep = step;
 
    requestMode('A');
    return;
  }
 
  report(
    "UNKNOWN COMMAND. Send ? then Enter"
  );
}
 
 
// ==================== SERIAL INPUT ====================
 
void readLines(
  Stream &stream,
  char *line,
  size_t &length,
  size_t capacity,
  void (*handler)(const char *)
) {
 
  while (stream.available() > 0) {
 
    int raw = stream.read();
 
    if (raw < 0) {
      break;
    }
 
    char c = (char)raw;
 
    if (
      c == '\n' ||
      c == '\r'
    ) {
 
      if (length) {
 
        line[length] = '\0';
 
        handler(line);
 
        length = 0;
      }
 
    } else if (
      length < capacity - 1
    ) {
 
      line[length++] = c;
 
    } else {
 
      length = 0;
    }
  }
}
 
 
// ==================== SETUP ====================
 
void setup() {
 
  const pin_size_t pins[] = {
    RELAY_V,
    RELAY_I,
    RELAY_A,
    MUX_A0,
    MUX_A1,
    MUX_EN
  };
 
  for (
    size_t n = 0;
    n < sizeof(pins) / sizeof(pins[0]);
    ++n
  ) {
 
    digitalWrite(pins[n], LOW);
 
    pinMode(pins[n], OUTPUT);
  }
 
  measurementOff();
 
  // ADC CNV pin
  digitalWrite(ADC_CNV, LOW);
 
  pinMode(ADC_CNV, OUTPUT);
 
  // ADC SPI1
  SPI.setSCLK(PA5);
  SPI.setMISO(PA6);
  SPI.setMOSI(PA7);
 
  SPI.begin();
 
  // USB CDC
  Serial.begin(BAUD);
 
  // UART to ESP32
  generatorLink.begin(BAUD);
 
  // UART to Raspberry Pi
  piLink.begin(BAUD);
 
  delay(100);
 
  generatorLink.println("STOP");
 
  report(
    "SPECTER STM32 READY: "
    "v 1.50 | i 25.00 | "
    "a 1000 8 | 0 | p | ?"
  );
 
  report("V-CAL: 4.096 V REF, 2.048 V NOMINAL MIDPOINT, NEGATIVE POLARITY");
}
 
 
// ==================== MAIN LOOP ====================
 
void loop() {
 
  // ESP32 UART
  readLines(
    generatorLink,
    espLine,
    espLen,
    sizeof(espLine),
    onEspLine
  );
 
  // USB Serial Monitor
  readLines(
    Serial,
    usbLine,
    usbLen,
    sizeof(usbLine),
    onConsoleLine
  );
 
  // Raspberry Pi UART
  readLines(
    piLink,
    piLine,
    piLen,
    sizeof(piLine),
    onConsoleLine
  );
 
  uint32_t now = millis();
 
  // Mode ACK timeout
  if (
    pendingMode != '0' &&
    now - pendingAt > MODE_ACK_MS
  ) {
 
    stopAll("ERR MODE ACK TIMEOUT");
  }
 
  // Communication watchdog
  if (activeMode != '0') {
 
    if (
      now - lastAlive >
      LINK_LOSS_MS
    ) {
 
      stopAll(
        "ERR GENERATOR LINK LOST; "
        "RELAYS OFF"
      );
 
    } else if (
      now - lastKeep >= HEARTBEAT_MS
    ) {
 
      generatorLink.print("KEEP ");
      generatorLink.println(activeMode);
 
      lastKeep = now;
    }
  }
 
  // ADC measurement
  serviceMeasurement(millis());
}
