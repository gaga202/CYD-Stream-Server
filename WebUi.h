/**
 * Datei    WebUi.h / WebUi.cpp / WebPage.h
 *
 * Zweck    Weboberfläche auf Port 80 (ESP Async WebServer) und WLAN-
 *          Einrichtungsportal ("Captive Portal").
 *
 *          Normalbetrieb   http://<IP>/  : Jetzt läuft, Bedienung (zurück,
 *                          Pause, weiter, Zufall), Einstellungen, Playlist
 *                          neu einlesen, Neustart.
 *          Portal          Kein WLAN eingetragen oder keine Verbindung:
 *                          Der CYD öffnet das WLAN "CYD-Stream-Setup". Wer
 *                          sich verbindet, bekommt die Einstellungsseite
 *                          automatisch angezeigt (DNS leitet alle Namen auf
 *                          192.168.4.1 um).
 *
 *          Die Anfragen laufen im Task von AsyncTCP, nicht in loop(). Damit
 *          SD-Karte und Playlist nur von loop() benutzt werden, legt die
 *          Weboberfläche Befehle und neue Einstellungen in einer
 *          Warteschlange ab (takeCommand/takeConfig). Den Status bekommt sie
 *          von loop() als fertiges JSON (setStatus).
 *
 * API      GET  /api/status   Status (JSON)
 *          GET  /api/config   Einstellungen ohne Passwörter (JSON)
 *          POST /api/config   Einstellungen ändern (Formularfelder), danach Neustart
 *          POST /api/cmd      c=prev|next|pause|shuffle|rescan|restart
 *          GET  /api/scan     WLAN-Liste (startet bei Bedarf eine Suche)
 */
#pragma once
#include <Arduino.h>
#include <vector>

enum class WebCmd : uint8_t { None, Prev, Next, Pause, Shuffle, Rescan, Restart };

using ConfigChanges = std::vector<std::pair<String, String>>;

namespace WebUi
{
  void   begin(bool portalMode, const String &webPassword);
  void   loop();                              // DNS des Portals bedienen
  void   setStatus(const String &json);
  void   setConfig(const String &json);
  WebCmd takeCommand();
  bool   takeConfig(ConfigChanges &out);
  uint32_t requestCount();                    // Anzahl Anfragen seit Start (Diagnose)
  uint32_t rejectedCount();                   // wegen Speichermangel verworfene Anfragen
  uint32_t lastRequestMs();                  // Zeitpunkt der letzten Anfrage (Portal: jemand verbunden?)
}
