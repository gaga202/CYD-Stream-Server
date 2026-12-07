/**
 * Datei    Ui.h / Ui.cpp
 *
 * Zweck    Statusanzeige des Stream-Servers (ohne Touch, bedient wird über
 *          die Weboberfläche). Hochformat 240 x 320 oder Querformat 320 x 240.
 *
 *   +------------------------------+
 *   | CYD-Stream         Hörer: 2  |  Kopfzeile
 *   | http://192.168.1.60:8000/... |  Stream-Adresse für das Radio
 *   |------------------------------|
 *   | Stück 3 / 57     Zufall      |
 *   | Interpret                    |
 *   | Titel (bis zu 2 Zeilen)      |
 *   | [==========-------------]    |  Fortschritt
 *   | 1:23                 3:45    |
 *   | 128 kbit/s · 44,1 kHz        |
 *   |------------------------------|
 *   | Web  http://192.168.1.60/    |  Weboberfläche
 *   | FTP  192.168.1.60  (cyd)     |  FTP-Zugang
 *   +------------------------------+
 *
 *   Neu gezeichnet wird nur, was sich geändert hat.
 */
#pragma once
#include <Arduino.h>
#include "lgfx_cyd.h"

struct UiStatus
{
  String   name;
  String   url;                 // Stream-Adresse
  String   webUrl;              // Weboberfläche
  String   ftpInfo;             // z.B. "192.168.1.60 (cyd)"
  bool     wifiOk     = false;
  int      listeners  = 0;
  size_t   trackNo    = 0;
  size_t   trackCount = 0;
  String   artist;
  String   title;
  uint32_t elapsedMs  = 0;
  uint32_t durationMs = 0;
  uint16_t bitrate    = 0;
  uint32_t sampleRate = 0;
  uint8_t  channels   = 0;
  bool     paused     = false;
  bool     shuffle    = false;
  bool     ftpActive  = false;  // gerade eine FTP-Verbindung offen
};

class Ui
{
public:
  void begin(LGFX &lcd, uint8_t rotation);
  void setRotation(uint8_t rotation);
  void message(const String &head, const String &line1, const String &line2 = "",
               const String &line3 = "", uint16_t color = TFT_WHITE);
  void update(const UiStatus &s, bool force = false);

private:
  void   drawHeader(const UiStatus &s);
  void   drawUrl(const UiStatus &s);
  void   drawTrack(const UiStatus &s);
  void   drawProgress(const UiStatus &s);
  void   drawFormat(const UiStatus &s);
  void   drawAccess(const UiStatus &s);
  String fit(const String &s, int maxWidth);
  static String mmss(uint32_t ms);

  LGFX    *_lcd = nullptr;
  UiStatus _last;
  bool     _mainDrawn = false;
};
