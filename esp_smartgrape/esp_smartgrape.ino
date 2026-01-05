#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <WiFiManager.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <Preferences.h>
#include <time.h>

// ----------------- CONFIG DEFAULTS -----------------
#define DEFAULT_PROD_HOST "yht.co.id"
#define DEFAULT_PROD_PORT 443
#define DEFAULT_SECRET "T4K3IFJ4W5A0UL4U99BY"

// Serial/UNO (Menggunakan Pin 18 & 19 sesuai update terakhirmu)
#define RXD2 18
#define TXD2 19
HardwareSerial SerialUno(2);

// Timing
unsigned long lastSendAt = 0;
const unsigned long SEND_INTERVAL_MS = 1000;      // Kirim kelembapan tiap 1 detik
unsigned long lastFetchAt = 0;
const unsigned long FETCH_INTERVAL_MS = 1000;     // AMBIL SETTING TIAP 1 DETIK (Disesuaikan)

// Variables
int lastHumidity = -1;
String inBuffer = "";
String settingsPayload = ""; 
String runtimeServer = DEFAULT_PROD_HOST;
String runtimeSecret = DEFAULT_SECRET;
const char* URI_POST = "/iot/suhu";
const char* URI_SETTINGS = "/setting/all";

WiFiClientSecure secureClient;

// ----------------- FUNGSI AMBIL SETTING (GET) -----------------
bool fetchSettingsOnce() {
  secureClient.setInsecure(); // Bypass SSL check untuk kecepatan
  HTTPClient http;
  
  // URL lengkap dengan https
  String url = "https://" + runtimeServer + URI_SETTINGS;
  
  if (http.begin(secureClient, url)) {
    http.addHeader("X-API-Key", runtimeSecret);
    http.addHeader("Host", runtimeServer);
    http.setTimeout(2000); // Timeout pendek agar loop tidak macet lama

    int httpCode = http.GET();
    if (httpCode == 200) {
      String payload = http.getString();
      DynamicJsonDocument doc(2048);
      DeserializationError err = deserializeJson(doc, payload);
      
      if (!err && doc.containsKey("data")) {
        JsonArray arr = doc["data"].as<JsonArray>();
        String out = "";
        for (JsonObject obj : arr) {
          const char* name = obj["namaSetting"] | "";
          const char* status = obj["status"] | "";
          if (strlen(name) == 0) continue;
          if (out.length() > 0) out += ";";
          out += String(name) + "=" + String(status);
        }
        if (out.length() > 0) {
          settingsPayload = out + "\n";
          // Langsung kirim ke UNO
          for (size_t i=0; i<settingsPayload.length(); ++i) {
            SerialUno.write((uint8_t)settingsPayload[i]);
            delayMicroseconds(200);
          }
          Serial.print("[SETTINGS] Sent to UNO: "); Serial.println(settingsPayload);
        }
      }
      http.end();
      return true;
    }
    http.end();
  }
  return false;
}

// ----------------- FUNGSI KIRIM DATA (POST) -----------------
bool postHumidityHTTPS(int humidity) {
  secureClient.setInsecure();
  HTTPClient http;
  String url = "https://" + runtimeServer + URI_POST;

  if (http.begin(secureClient, url)) {
    http.addHeader("Content-Type", "application/json");
    http.addHeader("X-API-Key", runtimeSecret);
    http.addHeader("Host", runtimeServer);

    String jsonPayload = "{\"humidity\":" + String(humidity) + "}";
    int httpCode = http.POST(jsonPayload);
    
    if (httpCode > 0) {
      Serial.printf("[POST] Success: %d\n", httpCode);
      http.end();
      return (httpCode >= 200 && httpCode < 300);
    }
    http.end();
  }
  return false;
}

void setup() {
  Serial.begin(115200);
  SerialUno.begin(9600, SERIAL_8N1, RXD2, TXD2);
  
  Serial.println("\n==== ESP32 Smart Grape - High Frequency Mode ====");
  
  WiFi.mode(WIFI_STA);
  WiFiManager wm;
  if (!wm.autoConnect("ESP32-Setup-AP")) {
    Serial.println("Gagal konek WiFi, restart...");
    delay(2000);
    ESP.restart();
  }
  
  Serial.println("WiFi Terhubung!");
}

void loop() {
  // 1. Baca data dari UNO
  while (SerialUno.available()) {
    char c = SerialUno.read();
    if (c == '\n') {
      inBuffer.trim();
      // Ambil angka saja dari buffer
      String digits = "";
      for (size_t i=0; i<inBuffer.length(); i++) {
        if (isDigit(inBuffer[i])) digits += inBuffer[i];
      }
      if (digits.length() > 0) {
        lastHumidity = digits.toInt();
        Serial.print("[UNO] Humidity Received: "); Serial.println(lastHumidity);
      }
      inBuffer = "";
    } else {
      inBuffer += c;
    }
  }

  unsigned long now = millis();

  // 2. Ambil Settings dari Server (Setiap 1 Detik)
  if (now - lastFetchAt >= FETCH_INTERVAL_MS) {
    lastFetchAt = now;
    fetchSettingsOnce();
  }

  // 3. Kirim Humidity ke Server (Setiap 1 Detik)
  if (now - lastSendAt >= SEND_INTERVAL_MS) {
    lastSendAt = now;
    if (lastHumidity >= 0) {
      postHumidityHTTPS(lastHumidity);
    }
  }
}