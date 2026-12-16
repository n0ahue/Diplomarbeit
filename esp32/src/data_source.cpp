#include "data_source.h"
#include "config.h"
#include "secrets.h"
#include <WiFi.h>
#include <HTTPClient.h>
#include <math.h>
#include <SPI.h>
#include <Ethernet.h>
#include <esp_system.h>
#if __has_include(<esp_mac.h>)
#include <esp_mac.h>
#endif

// ---------- Beispieldaten (USE_SAMPLE_DATA) ----------
static const char* SAMPLE_JSON = R"({
 "active_count": 3,
 "data": [
  {"hex":"4B1805","call":"AUA123","alt":36000,"spd":450,"hdg":90.0,"lat":47.3,"lon":15.5,"type":"A320"},
  {"hex":"3C6444","call":"DLH4AB","alt":28000,"spd":420,"hdg":200.0,"lat":46.6,"lon":14.7,"type":"B737"},
  {"hex":"4CA123","call":"N/A","alt":12000,"spd":250,"hdg":330.0,"lat":47.0,"lon":15.2,"type":"GENERIC"}
 ]
})";

// ---------- Simulation (USE_SIMULATION) ----------
// Testflugzeuge fliegen geradeaus um den Antennenstandort und tauchen
// am gegenüberliegenden Rand wieder auf.
struct SimAc {
  const char* hex;
  const char* call;
  int   alt;     // ft
  int   spd;     // kn
  float hdg;     // Grad
  float x0, y0;  // Startposition in km (Ost / Nord) relativ zum Standort
};

static const SimAc SIM[] = {
  {"4B1805", "AUA123", 36000, 450,  90.0f, -60.0f,  20.0f},
  {"3C6444", "DLH4AB", 28000, 420, 200.0f,  20.0f,  60.0f},
  {"4CA123", "RYR7XZ", 12000, 250, 330.0f,  30.0f, -50.0f},
  {"440123", "EZY81B",  8000, 180,  45.0f, -70.0f, -60.0f},
  {"4A5AAB", "SWR19K", 30000, 480, 270.0f,  80.0f, -10.0f},
};

static float wrapKm(float v) {
  float w = fmodf(v + RANGE_KM, 2.0f * RANGE_KM);
  if (w < 0) w += 2.0f * RANGE_KM;
  return w - RANGE_KM;
}

static bool simulateJson(char* buf, size_t len) {
  const float t = (millis() / 1000.0f) * SIM_SPEEDUP;   // simulierte Sekunden
  const int count = sizeof(SIM) / sizeof(SIM[0]);
  const float kmPerDegLon = 111.0f * cosf(HOME_LAT * DEG_TO_RAD);

  int n = snprintf(buf, len, "{\"active_count\":%d,\"data\":[", count);
  for (int i = 0; i < count && n < (int)len; i++) {
    const SimAc& a = SIM[i];
    const float dist = a.spd * 0.000514444f * t;          // km seit Start
    const float h = a.hdg * DEG_TO_RAD;
    const float x = wrapKm(a.x0 + sinf(h) * dist);
    const float y = wrapKm(a.y0 + cosf(h) * dist);
    n += snprintf(buf + n, len - n,
      "%s{\"hex\":\"%s\",\"call\":\"%s\",\"alt\":%d,\"spd\":%d,\"hdg\":%.1f,"
      "\"lat\":%.4f,\"lon\":%.4f,\"type\":\"SIM\"}",
      i ? "," : "", a.hex, a.call, a.alt, a.spd, a.hdg,
      HOME_LAT + y / 111.0f, HOME_LON + x / kmPerDegLon);
  }
  if (n < (int)len) snprintf(buf + n, len - n, "]}");
  return n < (int)len;
}

// ---------- Ethernet-Abruf vom Pi (W5500) ----------
static bool ethReady = false;
static bool piError  = false;   // Pi hat geantwortet, meldet aber selbst einen Fehler

bool dataSourcePiReportedError() { return piError; }

static bool ethStart() {
  pinMode(ETH_CS_PIN, OUTPUT);
  digitalWrite(ETH_CS_PIN, HIGH);                 // W5500 erst einmal abwählen
  if (ETH_RST_PIN >= 0) {
    pinMode(ETH_RST_PIN, OUTPUT);
    digitalWrite(ETH_RST_PIN, LOW);  delay(50);
    digitalWrite(ETH_RST_PIN, HIGH); delay(200);
  }
  // Gleicher Bus wie der Touch (SPI wird dort ebenfalls mit diesen Pins gestartet).
  // Nur beim ersten Mal starten: ein Neustart des Busses waehrend des Betriebs
  // koennte den Touch stoeren.
  static bool spiStarted = false;
  if (!spiStarted) {
    SPI.begin(ETH_SCK, ETH_MISO, ETH_MOSI, -1);
    spiStarted = true;
  }
  Ethernet.init(ETH_CS_PIN);

  uint8_t mac[6];
  esp_read_mac(mac, ESP_MAC_WIFI_STA);
  mac[0] = (mac[0] & 0xFE) | 0x02;                // lokal verwaltete Unicast-MAC

  #if ETH_USE_DHCP
  // NEU: Adresse automatisch per DHCP holen (Schulnetz)
  if (Ethernet.begin(mac, 8000, 4000) == 0) {      // max. 8 s warten
    if (Ethernet.hardwareStatus() == EthernetNoHardware)
      Serial.println("W5500 nicht gefunden - Verkabelung und ETH_CS_PIN pruefen");
    else
      Serial.println("DHCP fehlgeschlagen - Kabel und Netz pruefen");
    return false;
  }
#else
  // ALT: feste Adresse (Direktverbindung zum Pi)
  Ethernet.begin(mac, IPAddress(ETH_MY_IP), IPAddress(ETH_PI_IP),
                 IPAddress(ETH_PI_IP), IPAddress(ETH_MASK));

  if (Ethernet.hardwareStatus() == EthernetNoHardware) {
    Serial.println("W5500 nicht gefunden - Verkabelung und ETH_CS_PIN pruefen");
    return false;
  }
#endif
  Serial.printf("W5500 gefunden, IP: %s\n", Ethernet.localIP().toString().c_str());
  return true;
}

static bool fetchEthernet(char* buf, size_t len) {
  piError = false;
  if (!ethReady) ethReady = ethStart();
  if (!ethReady) return false;
  Ethernet.maintain();   // DHCP-Lease verlängern (läuft nach ca. 1 Stunde ab)

  if (Ethernet.linkStatus() == LinkOFF) {
    Serial.println("Kein Netzwerkkabel erkannt");
    return false;
  }

  EthernetClient c;
  c.setConnectionTimeout(3000);
  if (!c.connect(IPAddress(ETH_PI_IP), PI_PORT)) {
    Serial.println("Verbindung zum Pi fehlgeschlagen");
    return false;
  }
  // HTTP/1.0: der Server antwortet ohne "chunked" und schliesst danach die Verbindung
  c.print("GET " PI_PATH " HTTP/1.0\r\nHost: pi\r\nConnection: close\r\n\r\n");

  const uint32_t t0 = millis();
  uint32_t last4 = 0;
  bool headerDone = false;
  char statusLine[13] = {0};                       // Anfang der Antwort, z. B. "HTTP/1.0 200"
  int  statusLen = 0;
  size_t n = 0;
  uint8_t chunk[256];                              // Blöcke statt Byte für Byte: schont den gemeinsamen SPI-Bus
  while ((c.connected() || c.available()) && millis() - t0 < 3000) {
    const int avail = c.available();
    if (avail <= 0) { delay(1); continue; }
    const int got = c.read(chunk, avail > (int)sizeof(chunk) ? (int)sizeof(chunk) : avail);
    if (got <= 0) continue;
    for (int i = 0; i < got; i++) {
      const char ch = (char)chunk[i];
      if (!headerDone) {
        if (statusLen < 12) statusLine[statusLen++] = ch;
        last4 = (last4 << 8) | (uint8_t)ch;
        if (last4 == 0x0D0A0D0Au) headerDone = true;   // Leerzeile = Ende der Header
      } else if (n < len - 1) {
        buf[n++] = ch;
      }
    }
  }
  c.stop();
  buf[n] = '\0';

  if (!headerDone || n == 0 || buf[0] != '{') {
    Serial.println("Ungueltige Antwort vom Pi");
    return false;
  }
  // Statuscode pruefen ("HTTP/1.0 200"): bei 503 meldet der Pi z. B. "readsb laeuft nicht"
  if (statusLen < 12 || atoi(statusLine + 9) != 200) {
    Serial.printf("Pi meldet Fehler: %s\n", statusLine);
    piError = true;
    return false;
  }
  return true;
}

// ---------- WLAN-Abruf vom Pi ----------
static bool wifiConnect(uint32_t timeoutMs) {
  if (WiFi.status() == WL_CONNECTED) return true;
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  const uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED && (millis() - t0) < timeoutMs) {
    delay(250);
  }
  if (WiFi.status() == WL_CONNECTED) {
    Serial.printf("WLAN verbunden, IP: %s\n", WiFi.localIP().toString().c_str());
    return true;
  }
  Serial.println("WLAN-Verbindung fehlgeschlagen");
  return false;
}

void dataSourceInit() {
  if (USE_SIMULATION || USE_SAMPLE_DATA) return;
  if (USE_ETHERNET) ethReady = ethStart();
  else wifiConnect(10000);
}

void dataSourceReset() {
  if (USE_SIMULATION || USE_SAMPLE_DATA) return;
  if (USE_ETHERNET) {
    // Alle Sockets des W5500 sauber schliessen, damit nach dem Neustart
    // keine halb offenen Verbindungen (und deren Speicher) uebrig bleiben.
    if (ethReady) {
      for (uint8_t i = 0; i < MAX_SOCK_NUM; i++) EthernetClient(i).stop();
    }
    ethReady = false;                               // wird beim nächsten Abruf neu gestartet
    return;
  }
  WiFi.disconnect(true);
  delay(200);
  wifiConnect(10000);
}

bool fetchAircraftJson(char* buf, size_t len) {
  if (USE_SIMULATION) return simulateJson(buf, len);

  if (USE_SAMPLE_DATA) {
    strlcpy(buf, SAMPLE_JSON, len);
    return true;
  }

  if (USE_ETHERNET) return fetchEthernet(buf, len);
  if (!wifiConnect(3000)) return false;

  HTTPClient http;
  http.setTimeout(3000);
  const String url = String("http://") + PI_HOST + ":" + String(PI_PORT) + PI_PATH;
  if (!http.begin(url)) {
    Serial.println("HTTP begin fehlgeschlagen");
    return false;
  }

  const int code = http.GET();
  if (code != HTTP_CODE_OK) {
    Serial.printf("HTTP-Fehler: %d\n", code);
    http.end();
    return false;
  }

  const String body = http.getString();
  http.end();

  if (body.length() >= len) {
    Serial.printf("Antwort zu groß: %u Byte\n", (unsigned)body.length());
    return false;
  }
  strlcpy(buf, body.c_str(), len);
  return true;
}
