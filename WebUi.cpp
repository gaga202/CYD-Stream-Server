#include "WebUi.h"
#include "WebPage.h"
#include "Util.h"
#include <WiFi.h>
#include <DNSServer.h>
#include <ESPAsyncWebServer.h>
#include <freertos/semphr.h>

namespace
{
  AsyncWebServer    server(80);
  DNSServer         dns;
  SemaphoreHandle_t mtx = nullptr;

  bool          portal = false;
  String        webPassword;
  String        statusJson = "{}";
  String        configJson = "{}";
  ConfigChanges pendingConfig;
  bool          configPending = false;
  WebCmd        cmdQueue[8];
  int           cmdHead = 0, cmdTail = 0;
  volatile uint32_t lastRequest = 0;
  volatile uint32_t reqCount = 0;
  volatile uint32_t rejected = 0;
  const uint32_t    LOW_HEAP  = 32000;   // darunter Web-Anfragen verwerfen (Reserve für WLAN/TCP)
  const uint32_t    LOW_BLOCK = 8000;
  const int         MAX_ACTIVE = 4;      // gleichzeitig bearbeitete Anfragen
  volatile int      active = 0;

  struct Lock
  {
    Lock()  { if (!mtx) mtx = xSemaphoreCreateMutex(); xSemaphoreTake(mtx, portMAX_DELAY); }
    ~Lock() { xSemaphoreGive(mtx); }
  };

  /** Passwortschutz (nur im Normalbetrieb und nur wenn ein Passwort gesetzt ist). */
  bool authOk(AsyncWebServerRequest *req)
  {
    lastRequest = millis();
    reqCount++;
    if (portal || webPassword.isEmpty()) return true;
    if (req->authenticate("admin", webPassword.c_str())) return true;
    req->requestAuthentication("CYD-Stream");
    return false;
  }

  void pushCommand(WebCmd c)
  {
    Lock l;
    int next = (cmdHead + 1) % 8;
    if (next == cmdTail) return;      // voll: Befehl verwerfen
    cmdQueue[cmdHead] = c;
    cmdHead = next;
  }

  void sendNoCache(AsyncWebServerRequest *req, int code, const char *type, const String &body)
  {
    AsyncWebServerResponse *r = req->beginResponse(code, type, body);
    r->addHeader("Cache-Control", "no-store");
    req->send(r);
  }

  String scanJson()
  {
    int n = WiFi.scanComplete();
    if (n == WIFI_SCAN_FAILED)                 // noch keine Suche gelaufen
    {
      WiFi.scanNetworks(true);
      return "{\"scanning\":true}";
    }
    if (n == WIFI_SCAN_RUNNING) return "{\"scanning\":true}";

    // doppelte SSIDs (mehrere Access Points) zusammenfassen, nach Signal sortieren
    std::vector<std::pair<String, int>> nets;
    for (int i = 0; i < n; i++)
    {
      String ssid = WiFi.SSID(i);
      int    rssi = WiFi.RSSI(i);
      if (ssid.isEmpty()) continue;
      bool found = false;
      for (auto &e : nets)
        if (e.first == ssid) { if (rssi > e.second) e.second = rssi; found = true; }
      if (!found) nets.push_back({ ssid, rssi });
    }
    WiFi.scanDelete();
    std::sort(nets.begin(), nets.end(), [](auto &a, auto &b) { return a.second > b.second; });

    String j = "{\"scanning\":false,\"networks\":[";
    for (size_t i = 0; i < nets.size() && i < 25; i++)
    {
      if (i) j += ",";
      j += "{\"ssid\":\"" + jsonEscape(nets[i].first) + "\",\"rssi\":" + String(nets[i].second) + "}";
    }
    return j + "]}";
  }
}

namespace WebUi
{

void begin(bool portalMode, const String &password)
{
  if (!mtx) mtx = xSemaphoreCreateMutex();
  portal = portalMode;
  webPassword = password;

  if (portal) dns.start(53, "*", WiFi.softAPIP());   // jeder Name -> Portal

  // Speicherschutz: Kommen sehr viele Anfragen auf einmal (z.B. aufgestaute
  // Abfragen eines Browsers nach einem Neustart), wird der Heap knapp. Dann
  // Anfragen sofort verwerfen, statt beim Antworten am Speicher zu scheitern
  // (das bricht sonst mit abort() ab und der CYD startet neu).
  server.addMiddleware([](AsyncWebServerRequest *req, ArMiddlewareNext next) {
    // Anfragen stauen sich, wenn das WLAN kurz hängt (Antworten gehen nicht
    // raus, der Browser fragt weiter). Deshalb auch die Anzahl begrenzen.
    if (active >= MAX_ACTIVE || ESP.getFreeHeap() < LOW_HEAP || ESP.getMaxAllocHeap() < LOW_BLOCK)
    {
      rejected++;
      req->abort();
      return;
    }
    active++;
    req->onDisconnect([]() { if (active > 0) active--; });
    next();
  });

  server.on("/", HTTP_GET, [](AsyncWebServerRequest *req) {
    if (!authOk(req)) return;
    AsyncWebServerResponse *r = req->beginResponse(200, "text/html; charset=utf-8",
                                                           (const uint8_t *)INDEX_HTML, strlen_P(INDEX_HTML));   // direkt aus dem Flash, ohne Kopie im RAM
    r->addHeader("Cache-Control", "no-store");
    req->send(r);
  });

  server.on("/api/status", HTTP_GET, [](AsyncWebServerRequest *req) {
    if (!authOk(req)) return;
    String body;
    { Lock l; body = statusJson; }
    sendNoCache(req, 200, "application/json", body);
  });

  server.on("/api/config", HTTP_GET, [](AsyncWebServerRequest *req) {
    if (!authOk(req)) return;
    String body;
    { Lock l; body = configJson; }
    sendNoCache(req, 200, "application/json", body);
  });

  server.on("/api/config", HTTP_POST, [](AsyncWebServerRequest *req) {
    if (!authOk(req)) return;
    ConfigChanges kv;
    for (size_t i = 0; i < req->params(); i++)
    {
      const AsyncWebParameter *p = req->getParam(i);
      if (p->isPost()) kv.push_back({ p->name(), p->value() });
    }
    if (kv.empty()) { sendNoCache(req, 400, "application/json", "{\"ok\":false,\"error\":\"keine Daten\"}"); return; }
    {
      Lock l;
      pendingConfig = kv;
      configPending = true;
    }
    sendNoCache(req, 200, "application/json", "{\"ok\":true}");
  });

  server.on("/api/cmd", HTTP_POST, [](AsyncWebServerRequest *req) {
    if (!authOk(req)) return;
    String c = req->hasParam("c", true) ? req->getParam("c", true)->value() : String();
    WebCmd cmd = WebCmd::None;
    if      (c == "prev")    cmd = WebCmd::Prev;
    else if (c == "next")    cmd = WebCmd::Next;
    else if (c == "pause")   cmd = WebCmd::Pause;
    else if (c == "shuffle") cmd = WebCmd::Shuffle;
    else if (c == "rescan")  cmd = WebCmd::Rescan;
    else if (c == "restart") cmd = WebCmd::Restart;
    if (cmd == WebCmd::None) { sendNoCache(req, 400, "application/json", "{\"ok\":false}"); return; }
    pushCommand(cmd);
    sendNoCache(req, 200, "application/json", "{\"ok\":true}");
  });

  server.on("/api/scan", HTTP_GET, [](AsyncWebServerRequest *req) {
    if (!authOk(req)) return;
    sendNoCache(req, 200, "application/json", scanJson());
  });

  // Captive Portal: alle unbekannten Adressen (auch die Prüfadressen von
  // Android, iOS, Windows wie /generate_204, /hotspot-detect.html,
  // /connecttest.txt) auf die Einstellungsseite umleiten.
  server.onNotFound([](AsyncWebServerRequest *req) {
    lastRequest = millis();
    reqCount++;
    if (portal)
      req->redirect("http://" + WiFi.softAPIP().toString() + "/");
    else
      req->send(404, "text/plain", "Nicht gefunden");
  });

  server.begin();
  Serial.printf("Weboberfläche auf Port 80%s\n", portal ? " (Einrichtungsportal)" : "");
}

void loop()
{
  if (portal) dns.processNextRequest();
}

void setStatus(const String &json)
{
  Lock l;
  statusJson = json;
}

void setConfig(const String &json)
{
  Lock l;
  configJson = json;
}

WebCmd takeCommand()
{
  Lock l;
  if (cmdTail == cmdHead) return WebCmd::None;
  WebCmd c = cmdQueue[cmdTail];
  cmdTail = (cmdTail + 1) % 8;
  return c;
}

bool takeConfig(ConfigChanges &out)
{
  Lock l;
  if (!configPending) return false;
  out = pendingConfig;
  pendingConfig.clear();
  configPending = false;
  return true;
}

uint32_t lastRequestMs() { return lastRequest; }
uint32_t requestCount()  { return reqCount; }
uint32_t rejectedCount() { return rejected; }

}  // namespace WebUi
