#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

// --- KONSTANTA PIN ---
const int PIN_THROTTLE = 34; // Pin ADC untuk Potensiometer
const int PIN_BUZZER   = 25; // Pin untuk Buzzer (PWM / Nada)

// --- PARAMETER SISTEM ---
const int SCREEN_WIDTH  = 128;
const int SCREEN_HEIGHT = 64;
const int OLED_RESET    = -1;
const uint8_t OLED_ADDR = 0x3C;

const float MAX_CURRENT       = 30.0; // Arus puncak pada 100% Throttle (Ampere)
const float OVERCURRENT_ON    = 25.0; // Ambang batas alarm menyala (A)
const float OVERCURRENT_OFF   = 22.0; // Ambang batas alarm mati (A)

const int DEADZONE_LOW        = 80;   // Deadzone bawah ADC (~2%)
const int DEADZONE_HIGH       = 4015; // Deadzone atas ADC (~98%)
const float FILTER_ALPHA      = 0.15; // Faktor filter smoothing ADC (EMA)
const float LAG_ALPHA         = 0.08; // Faktor lag inersia motor pada arus

// --- INTERVAL WAKTU (millis) ---
const unsigned long INTERVAL_READ   = 20;  // Baca sensor setiap 20ms
const unsigned long INTERVAL_OLED   = 100; // Update layar setiap 100ms
const unsigned long INTERVAL_ALARM  = 200; // Nada putus-putus alarm setiap 200ms
const unsigned long INTERVAL_SERIAL = 500; // Kirim CSV ke serial setiap 500ms

// --- VARIABEL GLOBAL ---
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);

float filteredAdc   = 0.0;
float currentA      = 0.0;
int throttlePct     = 0;
bool isOverCurrent  = false;
bool buzzerState    = false;

unsigned long prevMillisRead   = 0;
unsigned long prevMillisOled   = 0;
unsigned long prevMillisAlarm  = 0;
unsigned long prevMillisSerial = 0;

// --- FUNGSI PROTOTIPE ---
void bacaThrottle();
void hitungArus();
void cekOverCurrent();
void aturBuzzer();
void updateDisplay();
void kirimSerialCSV();

void setup() {
  Serial.begin(115200);
  pinMode(PIN_THROTTLE, INPUT);
  pinMode(PIN_BUZZER, OUTPUT);

  if (!display.begin(SSD1306_SWITCHCAPVCC, OLED_ADDR)) {
    Serial.println(F("Gagal menginisialisasi SSD1306 OLED!"));
    while (true);
  }
  display.clearDisplay();
  display.display();

  // Inisialisasi pembacaan awal
  filteredAdc = analogRead(PIN_THROTTLE);
}

void loop() {
  unsigned long currentMillis = millis();

  // 1. Pembacaan Sensor & Filter (20 ms)
  if (currentMillis - prevMillisRead >= INTERVAL_READ) {
    prevMillisRead = currentMillis;
    bacaThrottle();
    hitungArus();
    cekOverCurrent();
  }

  // 2. Kontrol Alarm Buzzer (Non-blocking)
  aturBuzzer();

  // 3. Update OLED (100 ms)
  if (currentMillis - prevMillisOled >= INTERVAL_OLED) {
    prevMillisOled = currentMillis;
    updateDisplay();
  }

  // 4. Bonus: Kirim Data CSV (500 ms)
  if (currentMillis - prevMillisSerial >= INTERVAL_SERIAL) {
    prevMillisSerial = currentMillis;
    kirimSerialCSV();
  }
}

// A. Membaca & Memfilter Nilai Throttle
void bacaThrottle() {
  int rawAdc = analogRead(PIN_THROTTLE);

  // Exponential Moving Average (Filter / Perataan)
  filteredAdc = (FILTER_ALPHA * rawAdc) + ((1.0 - FILTER_ALPHA) * filteredAdc);

  // Penerapan Deadzone
  float adjustedAdc = filteredAdc;
  if (adjustedAdc < DEADZONE_LOW) adjustedAdc = 0;
  if (adjustedAdc > DEADZONE_HIGH) adjustedAdc = 4095;

  // Konversi ke 0 - 100%
  throttlePct = map((int)adjustedAdc, 0, 4095, 0, 100);
  throttlePct = constrain(throttlePct, 0, 100);
}

// B. Menghitung Simulasi Arus Baterai dengan Efek Lag (Inersia Motor)
void hitungArus() {
  float targetCurrent = (throttlePct / 100.0) * MAX_CURRENT;

  // Efek lag bertahap meniru motor
  currentA += (targetCurrent - currentA) * LAG_ALPHA;

  if (throttlePct == 0 && currentA < 0.1) {
    currentA = 0.0;
  }
}

// C. Logika Proteksi dengan Histeresis
void cekOverCurrent() {
  if (!isOverCurrent && currentA > OVERCURRENT_ON) {
    isOverCurrent = true; // Aktif jika > 25 A
  } else if (isOverCurrent && currentA < OVERCURRENT_OFF) {
    isOverCurrent = false; // Hanya mati jika turun di bawah 22 A
  }
}

// D. Alarm Buzzer Putus-putus
void aturBuzzer() {
  if (isOverCurrent) {
    unsigned long currentMillis = millis();
    if (currentMillis - prevMillisAlarm >= INTERVAL_ALARM) {
      prevMillisAlarm = currentMillis;
      buzzerState = !buzzerState;
      if (buzzerState) {
        tone(PIN_BUZZER, 2000); // Bunyi frekuensi 2 kHz
      } else {
        noTone(PIN_BUZZER);
      }
    }
  } else {
    noTone(PIN_BUZZER);
    buzzerState = false;
  }
}

// E. Menggambar Informasi ke OLED
void updateDisplay() {
  display.clearDisplay();

  // 1. Judul Header
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(0, 0);
  display.print(F("ECO-THROTTLE KHAD UMY"));
  display.drawFastHLine(0, 10, SCREEN_WIDTH, SSD1306_WHITE);

  // 2. Persentase Bukaan Throttle (Angka Besar)
  display.setCursor(0, 15);
  display.setTextSize(2);
  display.print(F("GAS: "));
  display.print(throttlePct);
  display.print(F("%"));

  // 3. Bar Visual
  display.drawRect(0, 34, SCREEN_WIDTH, 7, SSD1306_WHITE);
  int barWidth = map(throttlePct, 0, 100, 0, SCREEN_WIDTH - 4);
  display.fillRect(2, 36, barWidth, 3, SSD1306_WHITE);

  // 4. Pembacaan Arus Baterai
  display.setCursor(0, 45);
  display.setTextSize(1);
  display.print(F("ARUS: "));
  display.setTextSize(2);
  display.print(currentA, 1);
  display.setTextSize(1);
  display.print(F(" A"));

  // 5. Banner OVER CURRENT Berkedip
  if (isOverCurrent) {
    // Berkedip berdasarkan waktu alarm
    if (buzzerState) {
      display.fillRect(0, 0, SCREEN_WIDTH, 11, SSD1306_WHITE);
      display.setTextColor(SSD1306_BLACK);
      display.setCursor(14, 2);
      display.print(F("!! OVER CURRENT !!"));
    }
  }

  display.display();
}

// F. Bonus: Pengiriman Data Serial Format CSV
void kirimSerialCSV() {
  Serial.print(millis());
  Serial.print(F(","));
  Serial.print(throttlePct);
  Serial.print(F(","));
  Serial.print(currentA, 2);
  Serial.print(F(","));
  Serial.println(isOverCurrent ? F("OVER_CURRENT") : F("NORMAL"));
}

