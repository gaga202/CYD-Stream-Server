#include "Ui.h"
#include "Util.h"
#include "Calibri8pt8b.h"     // Fonts mit Umlauten (Zeichen 32..255), aus dem Radio-Projekt
#include "Calibri12pt8b.h"

// --- Farben -------------------------------------------------------------------
static const uint16_t COL_BG     = TFT_BLACK;
static const uint16_t COL_HEAD   = 0x10CB;   // dunkelblau
static const uint16_t COL_TEXT   = TFT_WHITE;
static const uint16_t COL_DIM    = 0x9CD3;   // grau
static const uint16_t COL_ACCENT = TFT_YELLOW;
static const uint16_t COL_ARTIST = 0x5EDF;   // hellblau
static const uint16_t COL_BAR    = 0x2D7F;

// --- Layout: wird in setRotation() für Hoch- bzw. Querformat gesetzt ------------
//  Hochformat 240 x 320: Titel zweizeilig
//  Querformat 320 x 240: Titel einzeilig
static int W, H;
static int Y_URL, Y_INFO, Y_ARTIST, Y_TITLE, TITLE_LINES, Y_BAR, Y_TIME, Y_FORMAT, Y_ACCESS;

static void setLayout(int w, int h)
{
  W = w;
  H = h;
  Y_URL = 31;
  if (H > W)   // Hochformat
  {
    TITLE_LINES = 2;
    Y_INFO   = 62;
    Y_ARTIST = 84;
    Y_TITLE  = 104;
    Y_BAR    = 170;
    Y_TIME   = 182;
    Y_FORMAT = 208;
  }
  else         // Querformat
  {
    TITLE_LINES = 1;
    Y_INFO   = 58;
    Y_ARTIST = 78;
    Y_TITLE  = 96;
    Y_BAR    = 126;
    Y_TIME   = 138;
    Y_FORMAT = 160;
  }
  Y_ACCESS = H - 46;
}


void Ui::begin(LGFX &lcd, uint8_t rotation)
{
  _lcd = &lcd;
  _lcd->init();
  _lcd->setBrightness(255);
  setRotation(rotation);
}

void Ui::setRotation(uint8_t rotation)
{
  _lcd->setRotation(rotation & 3);
  setLayout(_lcd->width(), _lcd->height());
  _lcd->fillScreen(COL_BG);
  _mainDrawn = false;
}

void Ui::message(const String &head, const String &line1, const String &line2, const String &line3, uint16_t color)
{
  _mainDrawn = false;
  LGFX &l = *_lcd;
  l.fillScreen(COL_BG);
  l.fillRect(0, 0, W, 26, COL_HEAD);
  l.setTextDatum(textdatum_t::top_left);
  l.setFont(&Calibri12pt8b);
  l.setTextColor(COL_TEXT);
  l.drawString(fit(head, W - 12).c_str(), 6, 3);

  l.setTextDatum(textdatum_t::top_center);
  l.setTextColor(color);
  l.drawString(fit(line1, W - 12).c_str(), W / 2, H / 2 - 40);
  l.setFont(&Calibri8pt8b);
  l.setTextColor(COL_ACCENT);
  l.drawString(fit(line2, W - 12).c_str(), W / 2, H / 2);
  l.setTextColor(COL_DIM);
  l.drawString(fit(line3, W - 12).c_str(), W / 2, H / 2 + 26);
  l.setTextDatum(textdatum_t::top_left);
}

void Ui::update(const UiStatus &s, bool force)
{
  if (!_mainDrawn)
  {
    _lcd->fillScreen(COL_BG);
    _lcd->drawFastHLine(0, 51, W, COL_HEAD);
    _lcd->drawFastHLine(0, Y_ACCESS - 6, W, COL_HEAD);
    _mainDrawn = true;
    force = true;
  }

  if (force || s.name != _last.name || s.listeners != _last.listeners) drawHeader(s);
  if (force || s.url != _last.url || s.wifiOk != _last.wifiOk)         drawUrl(s);
  if (force || s.trackNo != _last.trackNo || s.trackCount != _last.trackCount ||
      s.artist != _last.artist || s.title != _last.title || s.shuffle != _last.shuffle || s.paused != _last.paused)
    drawTrack(s);
  if (force || s.elapsedMs / 1000 != _last.elapsedMs / 1000 || s.durationMs != _last.durationMs)
    drawProgress(s);
  if (force || s.bitrate != _last.bitrate || s.sampleRate != _last.sampleRate || s.channels != _last.channels)
    drawFormat(s);
  if (force || s.webUrl != _last.webUrl || s.ftpInfo != _last.ftpInfo || s.ftpActive != _last.ftpActive ||
      s.wifiOk != _last.wifiOk)
    drawAccess(s);

  _last = s;
}


// --- Bereiche -------------------------------------------------------------------

void Ui::drawHeader(const UiStatus &s)
{
  LGFX &l = *_lcd;
  l.fillRect(0, 0, W, 26, COL_HEAD);
  l.setFont(&Calibri8pt8b);
  l.setTextColor(s.listeners ? TFT_GREEN : COL_DIM);
  String hl = "Hörer: " + String(s.listeners);
  int hw = l.textWidth(hl.c_str());
  l.drawString(hl.c_str(), W - 6 - hw, 6);

  l.setFont(&Calibri12pt8b);
  l.setTextColor(COL_TEXT);
  l.drawString(fit(s.name, W - 24 - hw).c_str(), 6, 3);
}

void Ui::drawUrl(const UiStatus &s)
{
  LGFX &l = *_lcd;
  l.fillRect(0, Y_URL, W, 18, COL_BG);
  l.setFont(&Calibri8pt8b);
  if (s.wifiOk)
  {
    l.setTextColor(COL_ACCENT);
    l.drawString(fit(s.url, W - 12).c_str(), 6, Y_URL);
  }
  else
  {
    l.setTextColor(TFT_RED);
    l.drawString("WLAN getrennt - verbinde neu ...", 6, Y_URL);
  }
}

void Ui::drawTrack(const UiStatus &s)
{
  LGFX &l = *_lcd;
  l.fillRect(0, Y_INFO, W, Y_BAR - Y_INFO - 2, COL_BG);

  l.setFont(&Calibri8pt8b);
  l.setTextColor(COL_DIM);
  if (s.trackCount)
    l.drawString(("Stück " + String(s.trackNo) + " / " + String(s.trackCount)).c_str(), 6, Y_INFO);
  String state = s.paused ? "PAUSE" : (s.shuffle ? "Zufall" : "der Reihe nach");
  l.setTextColor(s.paused ? COL_ACCENT : COL_DIM);
  l.drawString(state.c_str(), W - 6 - l.textWidth(state.c_str()), Y_INFO);

  l.setTextColor(COL_ARTIST);
  l.drawString(fit(s.artist, W - 12).c_str(), 6, Y_ARTIST);

  l.setFont(&Calibri12pt8b);
  l.setTextColor(COL_TEXT);
  if (TITLE_LINES < 2 || l.textWidth(s.title.c_str()) <= W - 12)
  {
    l.drawString(fit(s.title, W - 12).c_str(), 6, Y_TITLE);
    return;
  }

  // Hochformat: Titel an einer Wortgrenze auf zwei Zeilen umbrechen
  String first = s.title;
  while (!first.isEmpty() && l.textWidth(first.c_str()) > W - 12) utf8PopBack(first);
  int sp = first.lastIndexOf(' ');
  if (sp > (int)first.length() / 3) first.remove(sp);          // nur sinnvolle Wortgrenzen
  String rest = s.title.substring(first.length());
  rest.trim();
  l.drawString(first.c_str(), 6, Y_TITLE);
  l.drawString(fit(rest, W - 12).c_str(), 6, Y_TITLE + 24);
}

void Ui::drawProgress(const UiStatus &s)
{
  LGFX &l = *_lcd;
  const int x = 6, w = W - 12, h = 8;
  l.drawRect(x, Y_BAR, w, h, COL_DIM);
  int fillW = 0;
  if (s.durationMs > 0)
    fillW = (int)((uint64_t)std::min(s.elapsedMs, s.durationMs) * (w - 2) / s.durationMs);
  l.fillRect(x + 1, Y_BAR + 1, fillW, h - 2, COL_BAR);
  l.fillRect(x + 1 + fillW, Y_BAR + 1, w - 2 - fillW, h - 2, COL_BG);

  l.fillRect(0, Y_TIME, W, 16, COL_BG);
  l.setFont(&Calibri8pt8b);
  l.setTextColor(COL_DIM);
  l.drawString(mmss(s.elapsedMs).c_str(), x, Y_TIME);
  if (s.durationMs)
  {
    String d = mmss(s.durationMs);
    l.drawString(d.c_str(), x + w - l.textWidth(d.c_str()), Y_TIME);
  }
}

void Ui::drawFormat(const UiStatus &s)
{
  LGFX &l = *_lcd;
  l.fillRect(0, Y_FORMAT, W, 18, COL_BG);
  if (!s.sampleRate) return;
  char sr[12];
  snprintf(sr, sizeof(sr), "%.1f", s.sampleRate / 1000.0f);
  String srs = sr;
  srs.replace('.', ',');
  srs.replace(",0", "");
  String f = String(s.bitrate) + " kbit/s · " + srs + " kHz · " + (s.channels == 1 ? "Mono" : "Stereo");
  l.setFont(&Calibri8pt8b);
  l.setTextColor(COL_DIM);
  l.drawString(fit(f, W - 12).c_str(), 6, Y_FORMAT);
}

void Ui::drawAccess(const UiStatus &s)
{
  LGFX &l = *_lcd;
  l.fillRect(0, Y_ACCESS, W, H - Y_ACCESS, COL_BG);
  if (!s.wifiOk) return;
  l.setFont(&Calibri8pt8b);
  l.setTextColor(COL_DIM);
  l.drawString("Web", 6, Y_ACCESS);
  l.drawString("FTP", 6, Y_ACCESS + 20);
  l.setTextColor(COL_TEXT);
  l.drawString(fit(s.webUrl, W - 48).c_str(), 42, Y_ACCESS);
  l.setTextColor(s.ftpActive ? TFT_GREEN : COL_TEXT);
  l.drawString(fit(s.ftpInfo, W - 48).c_str(), 42, Y_ACCESS + 20);
}


// --- Hilfen -------------------------------------------------------------------------

/** Text mit dem aktuellen Font auf maxWidth Pixel kürzen ("..."). */
String Ui::fit(const String &s, int maxWidth)
{
  if (_lcd->textWidth(s.c_str()) <= maxWidth) return s;
  String t = s;
  while (!t.isEmpty())
  {
    utf8PopBack(t);
    String c = t + "...";
    if (_lcd->textWidth(c.c_str()) <= maxWidth) return c;
  }
  return "...";
}

String Ui::mmss(uint32_t ms)
{
  uint32_t sec = ms / 1000;
  char b[16];
  if (sec >= 3600) snprintf(b, sizeof(b), "%u:%02u:%02u", (unsigned)(sec / 3600), (unsigned)(sec / 60 % 60), (unsigned)(sec % 60));
  else             snprintf(b, sizeof(b), "%u:%02u", (unsigned)(sec / 60), (unsigned)(sec % 60));
  return b;
}
