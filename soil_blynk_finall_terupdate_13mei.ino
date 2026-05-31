#define BLYNK_PRINT Serial
#define BLYNK_TEMPLATE_ID    "TMPL6ZxE6hsTN"
#define BLYNK_TEMPLATE_NAME  "Sistem untuk mengukur kelembapan tanah"
#define BLYNK_AUTH_TOKEN     "QSjsrg3-kebY9aKuthx3IpuGc6gw7K99"

#include <WiFi.h>
#include <BlynkSimpleEsp32.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>


//  KONFIGURASI

const char* WIFI_SSID = "F";
const char* WIFI_PASS = "apaajadeh";

#define SOIL_PIN      34
#define SOIL_DRY_RAW  4095
#define SOIL_WET_RAW  673

#define THRESHOLD_DRY  45
#define THRESHOLD_WET  75

// FIX 1: Init minHumidity ke 0, bukan 100
// supaya nilai minimum tidak langsung 100%
float minHumidity     = 0.0;
float maxHumidity     = 0.0;

LiquidCrystal_I2C lcd(0x27, 16, 2);

// Interval
#define INTERVAL_SENSOR  2000
#define INTERVAL_BLYNK   5000
#define INTERVAL_STATS   10000
#define INTERVAL_UPTIME  60000


//  VARIABEL GLOBAL

BlynkTimer timer;

float currentHumidity = 0.0;
float sumHumidity     = 0.0;
int   countReadings   = 0;

bool alertKeringSent  = false;
bool alertBasahSent   = false;
bool statsInitialized = false;   // flag untuk set min/maks pembacaan pertama

unsigned long startMillis = 0;


//  HELPER: STATUS

String getStatus(float h) {
  if (h < THRESHOLD_DRY) return "Kering";
  if (h > THRESHOLD_WET) return "Basah";
  return "Lembab";
}


//  FUNGSI: BACA SENSOR (rata-rata 10 sampel)

float readSoilMoisture() {
  Serial.printf("[PIN32] Direct read: %d\n", analogRead(32));
  long sum = 0;
  for (int i = 0; i < 10; i++) {
    sum += analogRead(SOIL_PIN);
    delay(5);
  }
  int raw = sum / 10;
  long pct = map((long)raw, SOIL_DRY_RAW, SOIL_WET_RAW, 0, 100);
  float result = (float)constrain(pct, 0, 100);
  Serial.printf("[RAW ADC] %d → %.1f%% (%s)\n", raw, result, getStatus(result).c_str());
  return result;
}


//  FUNGSI: UPDATE LCD

void updateLCD(float h) {
  // Baris 0: nilai kelembaban
  lcd.setCursor(0, 0);
  lcd.print("Kelembaban:     ");
  lcd.setCursor(11, 0);
  lcd.print(String((int)h) + "%  ");

  // Baris 1: status kondisi
  lcd.setCursor(0, 1);
  String s = getStatus(h);
  if      (s == "Kering") lcd.print("Status: KERING  ");
  else if (s == "Basah")  lcd.print("Status: BASAH   ");
  else                    lcd.print("Status: LEMBAB  ");
}


//  FUNGSI: BACA SENSOR + AKUMULASI (timer INTERVAL_SENSOR)

void readSensor() {
  currentHumidity = readSoilMoisture();

  // FIX 3: set min/maks dari pembacaan pertama, bukan dari nilai init
  if (!statsInitialized) {
    minHumidity     = currentHumidity;
    maxHumidity     = currentHumidity;
    statsInitialized = true;
  }

  sumHumidity += currentHumidity;
  countReadings++;
  if (currentHumidity < minHumidity) minHumidity = currentHumidity;
  if (currentHumidity > maxHumidity) maxHumidity = currentHumidity;

  updateLCD(currentHumidity);
}


//  FUNGSI: KIRIM DATA KE BLYNK (timer INTERVAL_BLYNK)

void sendToBlynk() {
  if (!Blynk.connected()) return;

  Blynk.virtualWrite(V0, (int)currentHumidity);
  Blynk.virtualWrite(V1, getStatus(currentHumidity));
  Blynk.virtualWrite(V5, "Online");
  Blynk.virtualWrite(V7, 3.3);

  Serial.printf("[BLYNK] Dikirim → V0:%d%% V1:%s\n",
                (int)currentHumidity, getStatus(currentHumidity).c_str());

  // Alert
  if (currentHumidity < THRESHOLD_DRY && !alertKeringSent) {
    Blynk.logEvent("soil_kering",
      "Tanah KERING! Kelembaban: " + String((int)currentHumidity) + "%");
    alertKeringSent = true;
    alertBasahSent  = false;
    Serial.println("[ALERT] soil_kering terkirim");

  } else if (currentHumidity > THRESHOLD_WET && !alertBasahSent) {
    Blynk.logEvent("soil_basah",
      "Tanah BASAH! Kelembaban: " + String((int)currentHumidity) + "%");
    alertBasahSent  = true;
    alertKeringSent = false;
    Serial.println("[ALERT] soil_basah terkirim");

  } else if (currentHumidity >= THRESHOLD_DRY && currentHumidity <= THRESHOLD_WET) {
    alertKeringSent = false;
    alertBasahSent  = false;
  }
}


//  FUNGSI: STATISTIK (timer INTERVAL_STATS)

void updateStats() {
  if (!Blynk.connected() || countReadings == 0) return;

  float avg = sumHumidity / countReadings;
  Blynk.virtualWrite(V2, (int)avg);
  Blynk.virtualWrite(V3, (int)minHumidity);
  Blynk.virtualWrite(V4, (int)maxHumidity);

  Serial.printf("[STATS] Avg:%d%% Min:%d%% Maks:%d%%\n",
                (int)avg, (int)minHumidity, (int)maxHumidity);
}


//  FUNGSI: UPTIME (timer INTERVAL_UPTIME)

void updateUptime() {
  if (!Blynk.connected()) return;
  unsigned long uptimeHr = (millis() - startMillis) / 3600000UL;
  Blynk.virtualWrite(V6, (int)uptimeHr);
  Serial.printf("[UPTIME] %lu jam\n", uptimeHr);
}


//  SETUP

void setup() {
  Serial.begin(115200);
  delay(500);
  startMillis = millis();

  // FIX 4: Init LCD SEBELUM Blynk.begin()
  // supaya LCD tidak terpengaruh delay koneksi WiFi/Blynk
  Wire.begin(21, 22);
  lcd.init();
  lcd.backlight();

  lcd.setCursor(0, 0);
  lcd.print("IoT Lingkungan 2");
  lcd.setCursor(0, 1);
  lcd.print("Connecting...   ");

  Serial.println("\n=== IoT Pengukur Lingkungan 2 ===");

  // Koneksi WiFi + Blynk
  Blynk.begin(BLYNK_AUTH_TOKEN, WIFI_SSID, WIFI_PASS, "blynk.cloud", 80);

  // Update LCD setelah konek
  lcd.setCursor(0, 1);
  if (Blynk.connected()) {
    lcd.print("Terhubung!      ");
    Serial.println("Blynk: Terhubung");
  } else {
    lcd.print("Gagal konek...  ");
    Serial.println("Blynk: Gagal konek");
  }
  delay(1500);

  // FIX 5: init ulang supaya LCD tidak blank karena noise I2C saat WiFi aktif
  lcd.init();
  lcd.backlight();
  lcd.clear();

  // Baca sensor pertama kali langsung
  readSensor();
  sendToBlynk();
  updateStats();

  // Daftarkan timer
  timer.setInterval(INTERVAL_SENSOR,  readSensor);
  timer.setInterval(INTERVAL_BLYNK,   sendToBlynk);
  timer.setInterval(INTERVAL_STATS,   updateStats);
  timer.setInterval(INTERVAL_UPTIME,  updateUptime);
}


//  LOOP
void loop() {
  Blynk.run();
  timer.run();
}
