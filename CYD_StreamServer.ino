/**
 * Projekt      CYD_StreamServer
 *
 * Zweck        MP3-Webradio-Sender auf dem ESP32-2432S028R ("Cheap Yellow
 *              Display", CYD). Die MP3-Dateien von der SD-Karte werden
 *              nacheinander und endlos im Kreis als Livestream ins WLAN
 *              gesendet:
 *
 *                  Stream          http://<IP>:8000/stream.mp3
 *                  Weboberfläche   http://<IP>/
 *                  FTP             ftp://<IP>  (Passive Mode)
 *
 *              - kein Dekodieren/Umkodieren: Die MP3-Frames werden unverändert
 *                weitergereicht, in Echtzeit getaktet (wie ein echter Sender)
 *              - ID3-Tags, Xing-Header und Müll zwischen den Frames werden
 *                übersprungen -> saubere Übergänge zwischen den Stücken
 *              - ICY-Metadaten: Das Radio zeigt "Interpret - Titel" an
 *              - bis zu 4 Hörer gleichzeitig
 *              - Weboberfläche: Bedienung (zurück, Pause, weiter, Zufall),
 *                Einstellungen, Playlist neu einlesen, Neustart
 *              - WLAN-Einrichtungsportal: Ohne WLAN-Verbindung öffnet der CYD
 *                das WLAN "CYD-Stream-Setup" mit der Einstellungsseite
 *              - FTP-Server: Musik und config.txt ohne Ausbau der Karte ändern,
 *                die Playlist wird danach automatisch neu eingelesen
 *              - Display (Hochformat): Stream-Adresse, Hörer, laufendes Stück,
 *                Zugangsdaten. Der Touch wird nicht benutzt.
 *
 * Einstellungen  /config.txt auf der SD-Karte, änderbar über die
 *                Weboberfläche. Vorlage: config.txt im Projektordner.
 *
 * Board        ESP32 Dev Module, Partition Scheme "Huge APP (3MB No OTA)"
 *              esp32 by Espressif 3.x (getestet mit 3.3.12)
 *
 * Bibliotheken LovyanGFX 1.2.x, ESP Async WebServer 3.x und Async TCP 3.x
 *              (beide von ESP32Async). Alles andere gehört zum Boardpaket.
 *
 * Pins         Display  HSPI   SCK 14, MOSI 13, MISO 12, CS 15, DC 2, BL 21
 *              SD-Karte VSPI   SCK 18, MOSI 23, MISO 19, CS 5
 */

#include <WiFi.h>
#include <esp_wifi.h>
#include <esp_heap_caps.h>
#include <ESPmDNS.h>
#include <SPI.h>
#include <SD.h>
#include "lgfx_cyd.h"
#include "Config.h"
#include "Mp3Source.h"
#include "StreamServer.h"
#include "FtpServer.h"
#include "WebUi.h"
#include "HomeAssistant.h"
#include "Ui.h"
#include "Util.h"


// ============================================================================
//  Konstanten
// ============================================================================

const int SD_SCK  = 18;
const int SD_MISO = 19;
const int SD_MOSI = 23;
const int SD_CS   = 5;
const uint32_t SD_FREQ = 20000000;          // 20 MHz; bei Lesefehlern 10000000 probieren

const uint8_t DEFAULT_ROTATION = 3;         // Hochformat, USB-Buchse unten
const char CONFIG_PATH[]  = "/config.txt";
const char STREAM_PATH[]  = "/stream.mp3";  // jeder Pfad liefert den Stream, angezeigt wird dieser
const char PORTAL_SSID[]  = "CYD-Stream-Setup";
// Sendeleistung. Volle Leistung ist der Normalfall. Bei Exemplaren mit schwacher
// Stromversorgung kann weniger (z.B. WIFI_POWER_8_5dBm) helfen.
const wifi_power_t WIFI_TX_POWER = WIFI_POWER_19_5dBm;

const int64_t  MAX_LAG_US          = 3000000;  // liegt die Sendeuhr weiter zurück: neu setzen statt aufholen
const int      MAX_FRAMES_PER_LOOP = 24;       // höchstens so viele Frames je loop()-Durchlauf
const uint32_t UI_INTERVAL_MS      = 500;
const uint32_t RESCAN_INTERVAL_MS  = 30000;    // ohne spielbare Dateien: so oft SD neu einlesen
const uint32_t WIFI_CONNECT_MS     = 30000;    // so lange beim Start auf das WLAN warten, sonst Portal
const uint32_t WIFI_RETRY_MS       = 120000;   // WLAN so lange weg: Verbindung neu anstossen
const uint32_t PORTAL_RETRY_MS     = 300000;   // Portal 5 min unbenutzt: neu starten und WLAN erneut versuchen
const uint32_t FTP_QUIET_MS        = 3000;     // nach FTP-Änderungen so lange Ruhe, dann Playlist neu einlesen
const size_t   MAX_FOLDERS         = 60;       // höchstens so viele Ordner in der Auswahl (Home Assistant)


// ============================================================================
//  Globale Objekte
// ============================================================================

LGFX         lcd;
Ui           ui;
ServerConfig cfg;
Mp3Source    source;
StreamServer server;
FtpServer    ftp;

uint8_t      frameBuf[Mp3Source::MAX_FRAME];
Mp3FrameInfo lastFrame;                  // Format des zuletzt gesendeten Frames (für Stille)

bool     portalMode     = false;         // WLAN-Einrichtungsportal aktiv
bool     paused         = false;
bool     noFiles        = false;
uint32_t noFilesSince   = 0;
int64_t  clockUs        = 0;             // Sendezeit des nächsten Frames (esp_timer, µs)
uint64_t clockRemainder = 0;             // Rest der Division, damit die Uhr nicht driftet
uint32_t shownTrack     = 0;
uint32_t lastUi         = 0;
uint32_t wifiLostSince  = 0;
uint32_t restartAt      = 0;             // != 0: zu diesem Zeitpunkt neu starten
volatile uint8_t wifiReason = 0;         // letzter Abbruchgrund (ESP-IDF wifi_err_reason_t)


// ============================================================================
//  Hilfsfunktionen
// ============================================================================

/** Häufige WLAN-Abbruchgründe in Klartext. */
const char *wifiReasonText(uint8_t r)
{
  switch (r)
  {
    case 2: case 15: case 202: case 204: return "Passwort falsch?";
    case 201: case 210: case 211:        return "WLAN nicht gefunden (nur 2,4 GHz)";
    case 212:                            return "Empfang zu schwach";
    case 0:                              return "";
    default:                             return "Verbindungsfehler";
  }
}

String localIp()
{
  return (portalMode ? WiFi.softAPIP() : WiFi.localIP()).toString();
}

String streamUrl()
{
  return "http://" + localIp() + ":" + String(cfg.streamPort) + STREAM_PATH;
}

UiStatus currentStatus()
{
  UiStatus s;
  s.name       = cfg.name;
  s.wifiOk     = WiFi.status() == WL_CONNECTED;
  s.url        = s.wifiOk ? streamUrl() : String("");
  s.webUrl     = "http://" + localIp() + "/";
  s.ftpInfo    = localIp() + "  (" + cfg.ftpUser + ")";
  s.ftpActive  = ftp.active();
  s.listeners  = server.listeners();
  s.paused     = paused;
  s.shuffle    = source.shuffle();
  s.bitrate    = lastFrame.bitrate;
  s.sampleRate = lastFrame.sampleRate;
  s.channels   = lastFrame.channels;
  if (noFiles)
  {
    s.artist = "Keine abspielbaren MP3-Dateien in";
    s.title  = cfg.musicDir;
  }
  else
  {
    s.trackNo    = source.position();
    s.trackCount = source.count();
    s.artist     = source.artist();
    s.title      = source.title();
    s.elapsedMs  = source.elapsedMs();
    s.durationMs = source.durationMs();
  }
  return s;
}

/** Status für die Weboberfläche. */
String statusJson(const UiStatus &s)
{
  String j = "{";
  j += "\"mode\":\"" + String(portalMode ? "ap" : "sta") + "\",";
  j += "\"name\":\"" + jsonEscape(s.name) + "\",";
  j += "\"ip\":\"" + localIp() + "\",";
  j += "\"ssid\":\"" + jsonEscape(portalMode ? String(PORTAL_SSID) : WiFi.SSID()) + "\",";
  j += "\"rssi\":" + String(portalMode ? 0 : WiFi.RSSI()) + ",";
  j += "\"stream_url\":\"" + jsonEscape(streamUrl()) + "\",";
  j += "\"listeners\":" + String(s.listeners) + ",";
  j += "\"no_files\":" + String(noFiles ? "true" : "false") + ",";
  j += "\"music_dir\":\"" + jsonEscape(cfg.musicDir) + "\",";
  j += "\"track_no\":" + String(s.trackNo) + ",";
  j += "\"track_count\":" + String(s.trackCount) + ",";
  j += "\"artist\":\"" + jsonEscape(s.artist) + "\",";
  j += "\"title\":\"" + jsonEscape(s.title) + "\",";
  j += "\"elapsed\":" + String(s.elapsedMs) + ",";
  j += "\"duration\":" + String(s.durationMs) + ",";
  j += "\"bitrate\":" + String(s.bitrate) + ",";
  j += "\"samplerate\":" + String(s.sampleRate) + ",";
  j += "\"channels\":" + String(s.channels) + ",";
  j += "\"paused\":" + String(s.paused ? "true" : "false") + ",";
  j += "\"shuffle\":" + String(s.shuffle ? "true" : "false") + ",";
  j += "\"ftp_user\":\"" + jsonEscape(cfg.ftpUser) + "\",";
  j += "\"ftp_active\":" + String(s.ftpActive ? "true" : "false") + ",";
  j += "\"mqtt\":\"" + jsonEscape(HomeAssistant::stateText()) + "\",";
  j += "\"uptime\":" + String(millis() / 1000) + ",";
  j += "\"heap\":" + String(ESP.getFreeHeap()) + ",";
  j += "\"heap_block\":" + String(ESP.getMaxAllocHeap());
  return j + "}";
}

bool mountSd()
{
  SD.end();
  // max. 5 gleichzeitig offene Dateien: jede belegt 4 KB Puffer (Sektorgröße
  // 4096), 8 wären 33 KB - der Speicher fehlt sonst dem WLAN-Treiber
  return SD.begin(SD_CS, SPI, SD_FREQ, "/sd", 5);
}

/** Mit dem WLAN verbinden. false, wenn es nach WIFI_CONNECT_MS nicht geklappt hat. */
bool connectWifi()
{
  WiFi.persistent(false);                     // Zugangsdaten nicht zusätzlich im Flash speichern (stehen in config.txt)
  WiFi.setHostname(cfg.hostname.c_str());     // vor WiFi.mode()/begin() setzen
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);                       // kein Modem-Sleep: gleichmässiger Datenfluss
  WiFi.setTxPower(WIFI_TX_POWER);
  WiFi.setAutoReconnect(true);
  WiFi.onEvent([](WiFiEvent_t, WiFiEventInfo_t info) { wifiReason = info.wifi_sta_disconnected.reason; },
               ARDUINO_EVENT_WIFI_STA_DISCONNECTED);

  if (!cfg.ip.isEmpty())
  {
    IPAddress ip, gw, sn, dns;
    if (ip.fromString(cfg.ip) && gw.fromString(cfg.gateway) && sn.fromString(cfg.subnet))
    {
      if (!dns.fromString(cfg.dns)) dns = gw;
      WiFi.config(ip, gw, sn, dns);
    }
    else
    {
      Serial.println("Feste IP unvollständig (ip, gateway, subnet) - nehme DHCP");
    }
  }

  // Neue Versuche macht setAutoReconnect() selbst; hier nur warten und anzeigen.
  WiFi.begin(cfg.ssid.c_str(), cfg.password.c_str());
  uint32_t t0 = millis();
  uint32_t shown = UINT32_MAX;
  uint8_t  loggedReason = 0;
  while (WiFi.status() != WL_CONNECTED)
  {
    if (millis() - t0 > WIFI_CONNECT_MS)
    {
      Serial.printf("WLAN %s: keine Verbindung (%s)\n", cfg.ssid.c_str(), wifiReasonText(wifiReason));
      return false;
    }
    if (wifiReason != loggedReason)
    {
      loggedReason = wifiReason;
      Serial.printf("WLAN: Verbindung fehlgeschlagen, Grund %u (%s)\n", wifiReason, wifiReasonText(wifiReason));
    }
    uint32_t sec = (millis() - t0) / 1000;
    if (sec != shown)
    {
      shown = sec;
      String info = String(sec) + " s";
      if (wifiReason) info += " - " + String(wifiReasonText(wifiReason));
      ui.message("WLAN", "Verbinde mit " + cfg.ssid + " ...", info, "", TFT_YELLOW);
    }
    delay(100);
  }
  Serial.printf("WLAN verbunden, IP %s, RSSI %d dBm\n", WiFi.localIP().toString().c_str(), WiFi.RSSI());
  return true;
}

/** WLAN-Einrichtungsportal: eigenes offenes WLAN, alle Seiten führen zu den Einstellungen. */
void startPortal(const String &reason)
{
  portalMode = true;
  WiFi.persistent(false);
  // Keine Verbindungsversuche zum eingetragenen WLAN mehr: Sie lassen das
  // Funkmodul den Kanal wechseln, dann ist der Access Point kaum zu sehen.
  WiFi.setAutoReconnect(false);
  WiFi.disconnect(true, true);
  delay(100);
  WiFi.mode(WIFI_AP_STA);                     // STA wird nur für die WLAN-Suche gebraucht
  bool ok = WiFi.softAP(PORTAL_SSID, nullptr, 6);
  WiFi.setTxPower(WIFI_TX_POWER);
  delay(200);
  WiFi.scanNetworks(true);                    // Liste schon mal vorbereiten
  Serial.printf("Einrichtungsportal: WLAN \"%s\" %s, Kanal %d, http://%s/ (%s)\n",
                PORTAL_SSID, ok ? "gestartet" : "FEHLER", WiFi.channel(),
                WiFi.softAPIP().toString().c_str(), reason.c_str());
  ui.message("WLAN einrichten", "WLAN: " + String(PORTAL_SSID),
             "dann http://" + WiFi.softAPIP().toString() + "/", reason, TFT_WHITE);
}

/** Neue Einstellungen aus der Weboberfläche übernehmen, speichern, neu starten. */
void applyConfig(const ConfigChanges &kv)
{
  ServerConfig n = cfg;
  for (auto &p : kv)
    if (!setConfigValue(n, p.first, p.second))
      Serial.printf("Web: unbekannte Einstellung '%s'\n", p.first.c_str());
  normalizeConfig(n);

  if (saveConfig(SD, CONFIG_PATH, n))
  {
    Serial.println("Einstellungen gespeichert, Neustart");
    ui.message("Einstellungen", "Gespeichert", "Neustart ...");
    restartAt = millis() + 1500;
  }
  else
  {
    Serial.println("Einstellungen konnten nicht gespeichert werden");
    ui.message("Einstellungen", "Speichern fehlgeschlagen", "SD-Karte prüfen", "", TFT_RED);
    lastUi = millis() + 5000;              // Meldung 5 s stehen lassen
  }
}

void rescanPlaylist()
{
  if (!portalMode) ui.message(cfg.name, "Lese " + cfg.musicDir + " ...");
  bool ok = noFiles ? source.begin(SD, cfg.musicDir, source.shuffle()) : source.rescan(cfg.musicDir);
  noFiles = !ok;
  if (noFiles) noFilesSince = millis();
  lastUi = 0;
  refreshFolders();
}

/** Ordner mit MP3s für die Auswahl in Home Assistant (nur wenn MQTT an ist). */
void refreshFolders()
{
  if (portalMode || !HomeAssistant::enabled()) return;
  HomeAssistant::setFolders(findMusicFolders(MAX_FOLDERS));
}

/** Musikordner wechseln (aus Home Assistant): speichern, Playlist laden, mit dem ersten Stück beginnen. */
void changeMusicDir(const String &dir)
{
  ServerConfig n = cfg;
  setConfigValue(n, "music_dir", dir);
  normalizeConfig(n);
  if (n.musicDir == cfg.musicDir) return;
  if (!SD.exists(n.musicDir))
  {
    Serial.printf("Musikordner %s gibt es nicht\n", n.musicDir.c_str());
    return;
  }
  cfg = n;
  if (!saveConfig(SD, CONFIG_PATH, cfg)) Serial.println("Musikordner: config.txt konnte nicht gespeichert werden");
  WebUi::setConfig(configJson(cfg));
  Serial.printf("Musikordner: %s\n", cfg.musicDir.c_str());
  ui.message(cfg.name, "Lese " + cfg.musicDir + " ...");
  noFiles = !source.begin(SD, cfg.musicDir, source.shuffle());
  if (noFiles) noFilesSince = millis();
  lastUi = 0;
}


// ============================================================================
//  Sender: Frames in Echtzeit in den Ringpuffer des Servers schieben
// ============================================================================

void pumpAudio()
{
  int64_t now = esp_timer_get_time();
  if (clockUs == 0 || now - clockUs > MAX_LAG_US)   // Start oder nach einer langen Pause
  {
    clockUs = now;
    clockRemainder = 0;
  }

  for (int n = 0; n < MAX_FRAMES_PER_LOOP && clockUs <= now; n++)
  {
    Mp3FrameInfo fi;
    size_t len;

    if (!paused && !noFiles)
    {
      Mp3Source::Result r = source.nextFrame(frameBuf, fi);
      if (r == Mp3Source::Result::Busy) break;     // Datei wird noch durchsucht
      if (r == Mp3Source::Result::NoFiles)
      {
        Serial.println("Keine abspielbaren MP3-Dateien");
        noFiles = true;
        noFilesSince = millis();
        continue;                                  // diesmal Stille senden
      }
      len = fi.length;
      lastFrame = fi;
    }
    else
    {
      len = makeSilentFrame(lastFrame, frameBuf);  // Pause: Stille, das Radio bleibt verbunden
      parseMp3Header(frameBuf, fi);
    }

    server.pushFrame(frameBuf, len, fi.bitrate);

    // Sendeuhr um die Dauer des Frames weiterstellen (exakt, ohne Rundungsdrift)
    clockRemainder += (uint64_t)fi.samples * 1000000ULL;
    clockUs        += clockRemainder / fi.sampleRate;
    clockRemainder %= fi.sampleRate;
  }
}


// ============================================================================
//  Befehle aus der Weboberfläche
// ============================================================================

void handleWeb()
{
  ConfigChanges kv;
  if (WebUi::takeConfig(kv)) applyConfig(kv);

  for (WebCmd c = WebUi::takeCommand(); c != WebCmd::None; c = WebUi::takeCommand())
  {
    switch (c)
    {
      case WebCmd::Prev:    if (!noFiles) { source.prev(); paused = false; } break;
      case WebCmd::Next:    if (!noFiles) { source.next(); paused = false; } break;
      case WebCmd::Pause:   paused = !paused; break;
      case WebCmd::Shuffle: source.setShuffle(!source.shuffle()); break;
      case WebCmd::Rescan:  rescanPlaylist(); break;
      case WebCmd::Restart: restartAt = millis() + 500; ui.message(cfg.name, "Neustart ..."); break;
      case WebCmd::None:    break;
    }
    lastUi = 0;                                   // Anzeige sofort aktualisieren
  }
}

/** Befehle aus Home Assistant (MQTT). Schalter setzen einen Zustand, statt umzuschalten. */
void handleHomeAssistant()
{
  for (HaCmd c = HomeAssistant::takeCommand(); c != HaCmd::None; c = HomeAssistant::takeCommand())
  {
    switch (c)
    {
      case HaCmd::Play:       paused = false; break;
      case HaCmd::Pause:      paused = true; break;
      case HaCmd::ShuffleOn:  source.setShuffle(true); break;
      case HaCmd::ShuffleOff: source.setShuffle(false); break;
      case HaCmd::Prev:       if (!noFiles) { source.prev(); paused = false; } break;
      case HaCmd::Next:       if (!noFiles) { source.next(); paused = false; } break;
      case HaCmd::Rescan:     rescanPlaylist(); break;
      case HaCmd::Restart:    restartAt = millis() + 500; ui.message(cfg.name, "Neustart ..."); break;
      case HaCmd::Folder:     changeMusicDir(HomeAssistant::takeFolder()); break;
      case HaCmd::None:       break;
    }
    lastUi = 0;
  }
}


// ============================================================================
//  Setup und Loop
// ============================================================================

// DIAGNOSE: fehlgeschlagene Speicheranforderung melden (Größe, Art, freier Heap)
static void IRAM_ATTR onAllocFailed(size_t size, uint32_t caps, const char *func)
{
  esp_rom_printf("!!! malloc %u Bytes (caps 0x%x) in %s fehlgeschlagen, frei %u, groesster Block %u, Task %s\n",
                 (unsigned)size, (unsigned)caps, func ? func : "?",
                 (unsigned)heap_caps_get_free_size(MALLOC_CAP_DEFAULT),
                 (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_DEFAULT),
                 pcTaskGetName(nullptr));
}

void setup()
{
  Serial.begin(115200);
  Serial.println("\nCYD_StreamServer startet");
  heap_caps_register_failed_alloc_callback(onAllocFailed);

  ui.begin(lcd, DEFAULT_ROTATION);   // bis config.txt gelesen ist
  ui.message("CYD Stream-Server", "Starte ...");

  // SD-Karte (VSPI)
  SPI.begin(SD_SCK, SD_MISO, SD_MOSI, SD_CS);
  while (!mountSd())
  {
    Serial.println("Keine SD-Karte gefunden");
    ui.message("SD-Karte", "Keine SD-Karte gefunden", "FAT32-Karte einlegen", "", TFT_RED);
    delay(2000);
  }

  String err;
  bool haveWifiConfig = loadConfig(SD, CONFIG_PATH, cfg, err);
  if (!haveWifiConfig) Serial.println("Konfiguration: " + err);
  if (cfg.rotation != DEFAULT_ROTATION) ui.setRotation(cfg.rotation);

  if (!haveWifiConfig)     startPortal("Kein WLAN eingetragen");
  else if (!connectWifi()) startPortal("Keine Verbindung: " + String(wifiReasonText(wifiReason)));

  // Playlist nur im Normalbetrieb (im Portal wird nicht gestreamt, der Speicher fehlt sonst)
  if (!portalMode)
  {
    ui.message(cfg.name, "Lese " + cfg.musicDir + " ...");
    noFiles = !source.begin(SD, cfg.musicDir, cfg.shuffle);
    if (noFiles) noFilesSince = millis();
  }

  // Stream und FTP nur im Normalbetrieb: im Portal braucht das WLAN (Access
  // Point + Suche) den Speicher selbst, sonst lädt die Einstellungsseite nicht
  if (!portalMode)
  {
    server.begin(cfg.streamPort, cfg.name);
    ftp.begin(SD, cfg.ftpUser, cfg.ftpPassword);
  }
  WebUi::setConfig(configJson(cfg));
  WebUi::setStatus(statusJson(currentStatus()));
  WebUi::begin(portalMode, cfg.webPassword);
  if (!portalMode)
  {
    HomeAssistant::begin(cfg);
    refreshFolders();
  }

  if (!portalMode && MDNS.begin(cfg.hostname.c_str()))
  {
    MDNS.addService("http", "tcp", 80);
    MDNS.addService("ftp", "tcp", 21);
  }

  Serial.printf("Stream: %s\nWeb:    http://%s/\n", streamUrl().c_str(), localIp().c_str());
  if (!portalMode) ui.update(currentStatus(), true);
}

void loop()
{
  // Lebenszeichen auf Serial (Diagnose): alle 10 s WLAN, Speicher, Hörer, Durchläufe
  static uint32_t hbLast = 0, hbLoops = 0, hbMaxLoopUs = 0, hbLoopStart = 0;
  uint32_t nowUs = micros();
  if (hbLoopStart) hbMaxLoopUs = std::max(hbMaxLoopUs, nowUs - hbLoopStart);
  hbLoopStart = nowUs;
  hbLoops++;
  if (millis() - hbLast >= 10000)
  {
    Serial.printf("[%lus] WLAN %s RSSI %d, Heap %u/%u min %u, Web %lu (verworfen %lu), Hörer %d, FTP %s, loop %lu/s max %lu ms\n",
                  millis() / 1000, WiFi.status() == WL_CONNECTED ? "ok" : "WEG", WiFi.RSSI(),
                  ESP.getFreeHeap(), ESP.getMaxAllocHeap(), ESP.getMinFreeHeap(),
                  WebUi::requestCount(), WebUi::rejectedCount(),
                  server.listeners(), ftp.active() ? "aktiv" : "-",
                  hbLoops / 10, hbMaxLoopUs / 1000);
    hbLast = millis();
    hbLoops = 0;
    hbMaxLoopUs = 0;
  }

  server.loop();
  if (!portalMode) pumpAudio();
  server.loop();          // frische Daten gleich verteilen
  if (!portalMode) ftp.loop();
  WebUi::loop();
  handleWeb();
  HomeAssistant::loop();
  handleHomeAssistant();

  // Stückwechsel: Titel für die ICY-Metadaten
  if (source.trackVersion() != shownTrack)
  {
    shownTrack = source.trackVersion();
    server.setTitle(source.icyTitle());
  }

  // nach FTP-Änderungen Playlist neu einlesen
  if (ftp.takeChanged(FTP_QUIET_MS)) rescanPlaylist();

  // keine Dateien: regelmässig neu einlesen (z.B. nachdem die Karte gesteckt wurde)
  if (!portalMode && noFiles && !ftp.active() && millis() - noFilesSince > RESCAN_INTERVAL_MS)
  {
    noFilesSince = millis();
    if (mountSd() && source.begin(SD, cfg.musicDir, source.shuffle())) noFiles = false;
  }

  if (restartAt && (int32_t)(millis() - restartAt) >= 0) ESP.restart();

  if (portalMode)
  {
    static uint32_t lastPortalLog = 0;
    if (millis() - lastPortalLog > 15000)
    {
      lastPortalLog = millis();
      int8_t txp = 0;
      esp_wifi_get_max_tx_power(&txp);
      Serial.printf("Portal aktiv: Kanal %d, Sendeleistung %.1f dBm, %d Gerät(e) verbunden\n",
                    WiFi.channel(), txp / 4.0f, WiFi.softAPgetStationNum());
    }

    // Diagnose: einmal die gefundenen WLANs mit Signalstärke ausgeben
    static bool scanLogged = false;
    int n = WiFi.scanComplete();
    if (!scanLogged && n >= 0)
    {
      scanLogged = true;
      Serial.printf("WLAN-Suche: %d Netze\n", n);
      for (int i = 0; i < n && i < 12; i++)
        Serial.printf("  %-32s %4d dBm  Kanal %d\n", WiFi.SSID(i).c_str(), WiFi.RSSI(i), WiFi.channel(i));
    }

    // Portal unbenutzt und ein WLAN ist eingetragen: neu starten und erneut versuchen
    // (z.B. wenn der Router beim Start noch nicht bereit war)
    if (!cfg.ssid.isEmpty() && WiFi.softAPgetStationNum() == 0 &&
        millis() - WebUi::lastRequestMs() > PORTAL_RETRY_MS && millis() > PORTAL_RETRY_MS)
    {
      Serial.println("Portal unbenutzt - versuche WLAN erneut");
      ESP.restart();
    }
  }
  else
  {
    // WLAN überwachen (setAutoReconnect erledigt das meiste; notfalls neu anstossen)
    if (WiFi.status() != WL_CONNECTED)
    {
      if (!wifiLostSince) wifiLostSince = millis();
      else if (millis() - wifiLostSince > WIFI_RETRY_MS)
      {
        Serial.println("WLAN weg - verbinde neu");
        WiFi.disconnect();
        delay(200);
        WiFi.begin(cfg.ssid.c_str(), cfg.password.c_str());
        wifiLostSince = millis();
      }
    }
    else
    {
      wifiLostSince = 0;
    }
  }

  if ((int32_t)(millis() - lastUi) >= (int32_t)UI_INTERVAL_MS)
  {
    lastUi = millis();
    UiStatus s = currentStatus();
    if (!portalMode && !restartAt) ui.update(s);
    WebUi::setStatus(statusJson(s));
    if (!portalMode) HomeAssistant::update(s, WiFi.RSSI(), streamUrl(), localIp(), cfg.musicDir);
  }
}
