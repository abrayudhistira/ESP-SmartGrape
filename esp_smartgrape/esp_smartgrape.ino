#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <WiFiManager.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <Preferences.h>

#define DEFAULT_PROD_HOST "yht.co.id"
#define DEFAULT_SECRET "T4K3IFJ4W5A0UL4U99BY"

// Pin & Serial
#define RESET_PIN 4 
#define RXD2 18
#define TXD2 19
HardwareSerial SerialUno(2);

// Timing
unsigned long lastSendAt = 0;
unsigned long lastFetchAt = 0;
const unsigned long INTERVAL_MS = 1000; // 1 Detik untuk GET & POST

// Variables
int lastHumidity = -1;
String inBuffer = "";
String settingsPayload = "";
String runtimeServer = DEFAULT_PROD_HOST;
String runtimeSecret = DEFAULT_SECRET;

WiFiClientSecure secureClient;

void checkResetButton() {
  if (digitalRead(RESET_PIN) == LOW) {
    int counter = 0;
    Serial.println("[RESET] Tombol ditekan, tahan 3 detik untuk reset WiFi...");
    while (digitalRead(RESET_PIN) == LOW && counter < 30) {
      delay(100);
      counter++;
    }
    if (counter >= 30) {
      Serial.println("[RESET] WiFi Cleared! Restarting...");
      WiFiManager wm;
      wm.resetSettings();
      delay(1000);
      ESP.restart();
    }
  }
}

bool fetchSettingsOnce() {
  secureClient.setInsecure();
  HTTPClient http;
  String url = "https://" + runtimeServer + "/setting/all";
  if (http.begin(secureClient, url)) {
    http.addHeader("X-API-Key", runtimeSecret);
    http.addHeader("Host", runtimeServer);
    http.setTimeout(2000);
    int httpCode = http.GET();
    if (httpCode == 200) {
      String payload = http.getString();
      DynamicJsonDocument doc(2048);
      if (!deserializeJson(doc, payload) && doc.containsKey("data")) {
        JsonArray arr = doc["data"].as<JsonArray>();
        String out = "";
        for (JsonObject obj : arr) {
          const char* n = obj["namaSetting"] | "";
          const char* s = obj["status"] | "";
          if (strlen(n) > 0) {
            if (out.length() > 0) out += ";";
            out += String(n) + "=" + String(s);
          }
        }
        // Di ESP32, bagian kirim ke UNO:
        if (out.length() > 0) {
            settingsPayload = out + "\n";
            // Kirim pelan-pelan (karakter per karakter)
            for (size_t i = 0; i < settingsPayload.length(); ++i) {
                SerialUno.write(settingsPayload[i]);
                delay(2); // Kasih jeda 2ms antar karakter agar SoftwareSerial Uno sempat baca
            }
            Serial.print("[SETTINGS] Sent to UNO: "); Serial.print(settingsPayload);
        }
      }
    }
    http.end();
    return true;
  }
  return false;
}

bool postHumidityHTTPS(int humidity) {
  secureClient.setInsecure();
  HTTPClient http;
  String url = "https://" + runtimeServer + "/iot/suhu";
  if (http.begin(secureClient, url)) {
    http.addHeader("Content-Type", "application/json");
    http.addHeader("X-API-Key", runtimeSecret);
    http.addHeader("Host", runtimeServer);
    String json = "{\"humidity\":" + String(humidity) + "}";
    int httpCode = http.POST(json);
    if (httpCode > 0) {
      Serial.printf("[POST] Humidity %d Success: %d\n", humidity, httpCode);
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
  pinMode(RESET_PIN, INPUT_PULLUP);
  
  WiFi.mode(WIFI_STA);
  WiFiManager wm;
  if (!wm.autoConnect("ESP32-SmartGrape")) {
    ESP.restart();
  }
  Serial.println("WiFi Connected!");
}

void loop() {
  checkResetButton();

  // BACA DARI UNO - Robust Parser
  while (SerialUno.available()) {
    char c = SerialUno.read();
    if (c == '\n') {
      inBuffer.trim();
      if (inBuffer.length() > 0) {
        // Cari angka pertama yang muncul di string
        int foundVal = -1;
        String temp = "";
        for(int i=0; i<inBuffer.length(); i++) {
          if(isDigit(inBuffer[i])) temp += inBuffer[i];
          else if(temp.length() > 0) break;
        }
        if(temp.length() > 0) {
          lastHumidity = temp.toInt();
          Serial.print("[UNO] Data Received: "); Serial.println(lastHumidity);
        }
      }
      inBuffer = "";
    } else if (c != '\r') {
      inBuffer += c;
    }
  }

  unsigned long now = millis();

  // GET Settings (1s)
  if (now - lastFetchAt >= INTERVAL_MS) {
    lastFetchAt = now;
    fetchSettingsOnce();
  }

  // POST Humidity (1s)
  if (now - lastSendAt >= INTERVAL_MS) {
    lastSendAt = now;
    if (lastHumidity >= 0) {
      postHumidityHTTPS(lastHumidity);
    } else {
      Serial.println("[DEBUG] Waiting for humidity from Uno...");
    }
  }
}