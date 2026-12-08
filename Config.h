/**
 * Datei    Config.h / Config.cpp
 *
 * Zweck    Einstellungen in /config.txt auf der SD-Karte.
 *          Format: eine Einstellung pro Zeile, "schluessel = wert".
 *          Zeilen mit # oder ; am Anfang sind Kommentare.
 *
 *          Die Datei kann von Hand, per FTP oder über die Weboberfläche
 *          bzw. das WLAN-Einrichtungsportal geändert werden. Beim Speichern
 *          aus der Weboberfläche wird sie komplett neu geschrieben.
 */
#pragma once
#include <Arduino.h>
#include <FS.h>

struct ServerConfig
{
  String   ssid;                       // WLAN-Name (leer -> Einrichtungsportal)
  String   password;                   // WLAN-Passwort
  String   name        = "CYD-Stream"; // Sendername (Display und icy-name)
  String   hostname    = "cyd-stream"; // Hostname im WLAN / mDNS
  uint16_t streamPort  = 8000;         // Port des Streams (Web-Oberfläche: 80)
  String   musicDir    = "/";          // Ordner mit den MP3-Dateien (inkl. Unterordner)
  bool     shuffle     = false;        // Zufallswiedergabe beim Start
  uint8_t  rotation    = 3;            // Hochformat: 3 = USB unten, 1 = USB oben; Querformat: 0 = USB rechts, 2 = USB links
  String   ip;                         // optional: feste IP-Adresse
  String   gateway;                    // optional, nötig bei fester IP
  String   subnet      = "255.255.255.0";
  String   dns;                        // optional, sonst = gateway
  String   ftpUser     = "cyd";        // FTP-Zugang
  String   ftpPassword = "cyd";
  String   webPassword;                // optional: Passwort der Weboberfläche (Benutzer "admin")
  String   mqttHost;                   // MQTT-Broker (IP oder Name), leer = MQTT aus
  uint16_t mqttPort    = 1883;
  String   mqttUser;
  String   mqttPassword;
  String   mqttTopic;                  // eigener Topic, leer = Hostname
};

/** Datei lesen. false + Meldung in err, wenn sie fehlt oder ssid leer ist (cfg hat dann Standardwerte). */
bool loadConfig(fs::FS &fs, const char *path, ServerConfig &cfg, String &err);

/** Datei komplett neu schreiben. */
bool saveConfig(fs::FS &fs, const char *path, const ServerConfig &cfg);

/** Einen Wert setzen ("ssid", "music_dir", ...). false bei unbekanntem Schlüssel. */
bool setConfigValue(ServerConfig &cfg, String key, String val);

/** Einstellungen als JSON für die Weboberfläche (Passwörter nur als "gesetzt ja/nein"). */
String configJson(const ServerConfig &cfg);

/** Werte prüfen und bereinigen (Port, Ordner, ...). */
void normalizeConfig(ServerConfig &cfg);
