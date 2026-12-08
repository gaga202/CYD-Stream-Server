#include "Mp3Source.h"
#include "Util.h"
#include <algorithm>
#include <numeric>
#include <dirent.h>
#include <strings.h>

// Einhängepunkt der SD-Karte im VFS (SD.begin(..., "/sd", ...)); für opendir()
static const char *VFS_ROOT = "/sd";

// ============================================================================
//  MP3-Frame-Header
// ============================================================================

static const uint16_t BITRATE_V1[16] = { 0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 0 };
static const uint16_t BITRATE_V2[16] = { 0,  8, 16, 24, 32, 40, 48, 56,  64,  80,  96, 112, 128, 144, 160, 0 };
static const uint32_t SAMPLERATE[3]  = { 44100, 48000, 32000 };

bool parseMp3Header(const uint8_t *p, Mp3FrameInfo &fi)
{
  if (p[0] != 0xFF || (p[1] & 0xE0) != 0xE0) return false;   // Synchronwort
  uint8_t version = (p[1] >> 3) & 3;                          // 0 = 2.5, 1 = reserviert, 2 = 2, 3 = 1
  uint8_t layer   = (p[1] >> 1) & 3;                          // 1 = Layer III
  uint8_t brIdx   = p[2] >> 4;
  uint8_t srIdx   = (p[2] >> 2) & 3;
  if (version == 1 || layer != 1) return false;
  if (brIdx == 0 || brIdx == 15) return false;                // "free format" wird nicht unterstützt
  if (srIdx == 3) return false;
  if ((p[3] & 3) == 2) return false;                          // Emphasis reserviert

  bool mpeg1    = (version == 3);
  fi.header     = ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
  fi.version    = version;
  fi.bitrate    = mpeg1 ? BITRATE_V1[brIdx] : BITRATE_V2[brIdx];
  fi.sampleRate = SAMPLERATE[srIdx] >> (mpeg1 ? 0 : (version == 2 ? 1 : 2));
  fi.samples    = mpeg1 ? 1152 : 576;
  fi.channels   = ((p[3] >> 6) == 3) ? 1 : 2;
  uint8_t pad   = (p[2] >> 1) & 1;
  fi.length     = (uint16_t)((mpeg1 ? 144000UL : 72000UL) * fi.bitrate / fi.sampleRate + pad);
  return fi.length > 4;
}

static bool sameStream(const Mp3FrameInfo &a, const Mp3FrameInfo &b)
{
  return a.version == b.version && a.sampleRate == b.sampleRate && a.channels == b.channels;
}

size_t makeSilentFrame(const Mp3FrameInfo &like, uint8_t *out)
{
  // Header wie das letzte Stück, aber ohne CRC und ohne Padding.
  // Seiteninformation und Hauptdaten = 0 -> der Decoder gibt Stille aus.
  uint32_t h = like.length ? like.header : 0xFFFB9000;   // Standard: MPEG-1, 128 kbit/s, 44,1 kHz, Stereo
  h |= 0x00010000;      // Protection-Bit = 1: kein CRC
  h &= ~0x00000200UL;   // kein Padding
  for (int i = 0; i < 4; i++) out[i] = (uint8_t)(h >> (24 - 8 * i));

  Mp3FrameInfo fi;
  if (!parseMp3Header(out, fi))
  {
    const uint8_t def[4] = { 0xFF, 0xFB, 0x90, 0x00 };
    memcpy(out, def, 4);
    parseMp3Header(out, fi);
  }
  memset(out + 4, 0, fi.length - 4);
  return fi.length;
}


// ============================================================================
//  Hilfsfunktionen für Tags
// ============================================================================

static uint32_t be32(const uint8_t *p)     { return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]; }
static uint32_t syncsafe(const uint8_t *p) { return ((uint32_t)(p[0] & 0x7F) << 21) | ((uint32_t)(p[1] & 0x7F) << 14) | ((uint32_t)(p[2] & 0x7F) << 7) | (p[3] & 0x7F); }

static String latin1ToUtf8(const uint8_t *p, size_t n)
{
  String s;
  for (size_t i = 0; i < n && p[i]; i++) appendUtf8(s, p[i]);
  s.trim();
  return s;
}

/** Textframe aus ID3v2 (erstes Byte = Kodierung) nach UTF-8. */
static String decodeId3Text(const uint8_t *buf, size_t n)
{
  String s;
  if (n < 2) return s;
  uint8_t enc = buf[0];
  size_t  i   = 1;

  if (enc == 0)                      // ISO-8859-1
  {
    s = latin1ToUtf8(buf + 1, n - 1);
  }
  else if (enc == 3)                 // UTF-8
  {
    for (; i < n && buf[i]; i++) s += (char)buf[i];
  }
  else                               // 1 = UTF-16 mit BOM, 2 = UTF-16BE
  {
    bool le = (enc == 1);
    if (enc == 1 && i + 1 < n)
    {
      if      (buf[i] == 0xFF && buf[i + 1] == 0xFE) { le = true;  i += 2; }
      else if (buf[i] == 0xFE && buf[i + 1] == 0xFF) { le = false; i += 2; }
    }
    while (i + 1 < n)
    {
      uint16_t u = le ? (buf[i] | (buf[i + 1] << 8)) : ((buf[i] << 8) | buf[i + 1]);
      i += 2;
      if (u == 0) break;
      uint32_t cp = u;
      if (u >= 0xD800 && u < 0xDC00 && i + 1 < n)          // Surrogatpaar
      {
        uint16_t u2 = le ? (buf[i] | (buf[i + 1] << 8)) : ((buf[i] << 8) | buf[i + 1]);
        if (u2 >= 0xDC00 && u2 < 0xE000)
        {
          cp = 0x10000 + (((uint32_t)u - 0xD800) << 10) + (u2 - 0xDC00);
          i += 2;
        }
        else cp = '?';
      }
      else if (u >= 0xD800 && u < 0xE000) cp = '?';
      appendUtf8(s, cp);
    }
  }
  s.trim();
  utf8Truncate(s, 150);
  return s;
}


// ============================================================================
//  Playlist
// ============================================================================

// Die Playlist steht als Textdatei auf der Karte, eine Zeile je Pfad.
static const char *LIST_PATH = "/.playlist.txt";
static const char *LIST_TMP  = "/.playlist.new";

bool Mp3Source::begin(fs::FS &fs, const String &dir, bool shuffle)
{
  closeTrack();
  _fs = &fs;
  _curPath = "";
  scanToFile(dir);
  _shuffle  = shuffle;
  buildOrder();
  _cur      = 0;
  _started  = false;
  _request  = 0;
  _badInRow = 0;
  _artist   = "";
  _title    = "";
  Serial.printf("Playlist: %u MP3-Dateien in %s\n", (unsigned)_offsets.size(), dir.c_str());
  return !_offsets.empty();
}

bool Mp3Source::rescan(const String &dir)
{
  if (!_fs) return false;
  uint32_t t0 = millis();
  String curPath = _file ? _curPath : String();

  scanToFile(dir);
  buildOrder();
  _badInRow = 0;

  // laufendes Stück in der neuen Liste wiederfinden; es spielt einfach weiter
  _cur = 0;
  int found = -1;
  if (!curPath.isEmpty())
  {
    File f = _fs->open(LIST_PATH, FILE_READ);
    for (size_t i = 0; f && i < _offsets.size(); i++)
    {
      String line = f.readStringUntil('\n');
      if (line == curPath) { found = i; break; }
    }
  }
  if (found >= 0)
  {
    auto o = std::find(_order.begin(), _order.end(), (uint16_t)found);
    if (_shuffle) { std::iter_swap(_order.begin(), o); _cur = 0; }
    else          { _cur = o - _order.begin(); }
  }
  else if (_file)
  {
    _cur = _order.empty() ? 0 : _order.size() - 1;   // gelöscht/umbenannt: danach mit dem ersten Stück weiter
  }
  Serial.printf("Playlist neu eingelesen: %u MP3-Dateien (%lu ms)\n", (unsigned)_offsets.size(), millis() - t0);
  if (_offsets.empty()) closeTrack();
  return !_offsets.empty();
}

/** Musikordner durchsuchen und die Pfade sortiert nach LIST_PATH schreiben. */
bool Mp3Source::scanToFile(const String &dir)
{
  std::vector<uint32_t> offsets;
  File out = _fs->open(LIST_TMP, FILE_WRITE);
  if (!out)
  {
    Serial.println("Playlist: kann /.playlist.new nicht schreiben (Karte schreibgeschützt?)");
    _offsets.clear();
    return false;
  }
  scanDir(out, dir, 0, offsets);
  out.close();
  _fs->remove(LIST_PATH);
  if (!_fs->rename(LIST_TMP, LIST_PATH))
  {
    Serial.println("Playlist: Umbenennen fehlgeschlagen");
    offsets.clear();
  }
  _offsets.swap(offsets);
  return !_offsets.empty();
}

static bool lessNoCase(const String &a, const String &b) { return strcasecmp(a.c_str(), b.c_str()) < 0; }

/**
 * Einen Ordner einlesen: erst seine MP3-Dateien (sortiert), dann die
 * Unterordner (sortiert). Direkt über opendir/readdir statt
 * File::openNextFile(), das jeden Eintrag öffnet und ein Vielfaches der Zeit
 * braucht - das Einlesen blockiert die Hauptschleife und damit den Stream.
 * Im RAM steht dabei nur der Inhalt des gerade gelesenen Ordners.
 */
void Mp3Source::scanDir(File &out, const String &dir, int depth, std::vector<uint32_t> &offsets)
{
  String base = dir.endsWith("/") ? dir : dir + "/";
  DIR *d = opendir((String(VFS_ROOT) + base).c_str());
  if (!d) return;

  std::vector<String> files, subdirs;
  struct dirent *e;
  while ((e = readdir(d)) != nullptr)
  {
    const char *name = e->d_name;
    if (name[0] == '.' || strncmp(name, "System Volume", 13) == 0) continue;   // versteckte Dateien, macOS-Schattendateien, Windows-Ordner
    if (e->d_type == DT_DIR)
    {
      if (depth < 4) subdirs.push_back(name);
      continue;
    }
    size_t n = strlen(name);
    if (n > 4 && strcasecmp(name + n - 4, ".mp3") == 0) files.push_back(name);
  }
  closedir(d);

  std::sort(files.begin(), files.end(), lessNoCase);
  for (auto &f : files)
  {
    if (offsets.size() >= MAX_FILES) return;
    offsets.push_back(out.position());
    out.print(base);
    out.print(f);
    out.print('\n');
  }
  files.clear();
  files.shrink_to_fit();

  std::sort(subdirs.begin(), subdirs.end(), lessNoCase);
  for (auto &s : subdirs) scanDir(out, base + s, depth + 1, offsets);
}

/** Pfad Nummer idx aus der Playlist-Datei lesen. */
String Mp3Source::pathAt(size_t idx) const
{
  if (idx >= _offsets.size()) return String();
  File f = _fs->open(LIST_PATH, FILE_READ);
  if (!f || !f.seek(_offsets[idx])) return String();
  return f.readStringUntil('\n');
}

void Mp3Source::buildOrder()
{
  _order.resize(_offsets.size());
  std::iota(_order.begin(), _order.end(), 0);
  if (_shuffle)
  {
    for (size_t i = _order.size(); i > 1; i--)          // Fisher-Yates
      std::swap(_order[i - 1], _order[esp_random() % i]);
  }
}

void Mp3Source::setShuffle(bool on)
{
  if (on == _shuffle) return;
  uint16_t curFile = _order.empty() ? 0 : _order[_cur];
  _shuffle = on;
  buildOrder();
  if (_order.empty()) return;
  // das laufende Stück spielt weiter; die Reihenfolge danach ändert sich
  if (_shuffle)
  {
    auto it = std::find(_order.begin(), _order.end(), curFile);
    if (it != _order.end()) std::iter_swap(_order.begin(), it);
    _cur = 0;
  }
  else
  {
    _cur = curFile;
  }
}

void Mp3Source::next() { _request = 1; }

void Mp3Source::prev() { _request = (elapsedMs() > 3000) ? 2 : -1; }

bool Mp3Source::advance(int dir)
{
  size_t n = _order.size();
  if (n == 0) return false;
  if (dir > 0)
  {
    if (++_cur >= n)
    {
      _cur = 0;
      if (_shuffle) buildOrder();   // nach jedem Durchgang neu mischen
    }
  }
  else
  {
    _cur = (_cur == 0) ? n - 1 : _cur - 1;
  }
  return openTrack(_cur);
}


// ============================================================================
//  Datei öffnen, Tags lesen
// ============================================================================

void Mp3Source::closeTrack()
{
  if (_file) _file.close();
  _bufLen = _bufPos = 0;
}

bool Mp3Source::openTrack(size_t orderPos)
{
  closeTrack();
  _cur = orderPos;
  _curPath = pathAt(_order[_cur]);
  const String &path = _curPath;

  _artist = "";
  _title  = "";
  _samples = 0;
  _framesOut = 0;
  _durationMs = 0;
  _synced = false;
  _firstFrame = true;
  _trackVersion++;

  _file = _fs->open(path, FILE_READ);
  if (!_file)
  {
    Serial.printf("Kann %s nicht öffnen\n", path.c_str());
    titleFromFileName(path);
    return false;
  }

  uint32_t size = _file.size();
  uint32_t audioStart = 0;
  _audioEnd = size;

  // ID3v1 am Dateiende (128 Bytes, beginnt mit "TAG")
  String v1Title, v1Artist;
  if (size > 128 && _file.seek(size - 128))
  {
    uint8_t t[128];
    if (_file.read(t, 128) == 128 && memcmp(t, "TAG", 3) == 0)
    {
      _audioEnd = size - 128;
      v1Title  = latin1ToUtf8(t + 3, 30);
      v1Artist = latin1ToUtf8(t + 33, 30);
    }
  }

  // ID3v2 am Dateianfang
  _file.seek(0);
  uint8_t h[10];
  if (_file.read(h, 10) == 10 && memcmp(h, "ID3", 3) == 0 && h[3] >= 2 && h[3] <= 4)
  {
    audioStart = 10 + syncsafe(h + 6) + ((h[5] & 0x10) ? 10 : 0);
    parseId3v2(h);
  }

  if (_title.isEmpty() && !v1Title.isEmpty())
  {
    _title  = v1Title;
    _artist = v1Artist;
  }
  if (_title.isEmpty()) titleFromFileName(path);

  if (audioStart >= _audioEnd) audioStart = 0;   // kaputter Tag: einfach von vorn suchen
  _file.seek(audioStart);
  _readPos = audioStart;

  Serial.printf("Stück %u/%u: %s\n", (unsigned)position(), (unsigned)count(), path.c_str());
  return true;
}

void Mp3Source::parseId3v2(const uint8_t *hdr)
{
  uint8_t  ver   = hdr[3];
  uint8_t  flags = hdr[5];
  uint32_t end   = 10 + syncsafe(hdr + 6);
  if (end > _file.size()) end = _file.size();
  if (ver < 4 && (flags & 0x80)) return;          // Unsynchronisation (selten): nicht auswerten

  uint32_t pos = 10;
  if ((flags & 0x40) && ver >= 3)                 // erweiterter Header
  {
    uint8_t e[4];
    _file.seek(pos);
    if (_file.read(e, 4) != 4) return;
    pos += (ver == 3) ? be32(e) + 4 : syncsafe(e);
  }

  const uint8_t hl = (ver == 2) ? 6 : 10;
  bool gotTitle = false, gotArtist = false;

  while (pos + hl <= end && !(gotTitle && gotArtist))
  {
    uint8_t fh[10];
    _file.seek(pos);
    if (_file.read(fh, hl) != hl) return;
    if (fh[0] == 0) return;                       // Padding erreicht

    uint32_t fsize;
    bool isTitle, isArtist, skip = false, dataLenInd = false;
    if (ver == 2)
    {
      fsize    = ((uint32_t)fh[3] << 16) | (fh[4] << 8) | fh[5];
      isTitle  = memcmp(fh, "TT2", 3) == 0;
      isArtist = memcmp(fh, "TP1", 3) == 0;
    }
    else
    {
      fsize    = (ver == 4) ? syncsafe(fh + 4) : be32(fh + 4);
      isTitle  = memcmp(fh, "TIT2", 4) == 0;
      isArtist = memcmp(fh, "TPE1", 4) == 0;
      if (ver == 3) skip = fh[9] & 0xC0;          // komprimiert / verschlüsselt
      else { skip = fh[9] & 0x0E; dataLenInd = fh[9] & 0x01; }
    }
    if (fsize == 0 || pos + hl + fsize > end) return;

    if (!skip && ((isTitle && !gotTitle) || (isArtist && !gotArtist)))
    {
      uint8_t  buf[256];
      uint32_t off = dataLenInd ? 4 : 0;
      if (fsize > off)
      {
        size_t n = std::min<size_t>(fsize - off, sizeof(buf));
        _file.seek(pos + hl + off);
        if (_file.read(buf, n) != (int)n) return;
        String s = decodeId3Text(buf, n);
        if (isTitle) { _title = s;  gotTitle = true; }
        else         { _artist = s; gotArtist = true; }
      }
    }
    pos += hl + fsize;
  }
}

void Mp3Source::titleFromFileName(const String &path)
{
  String base = path.substring(path.lastIndexOf('/') + 1);
  int dot = base.lastIndexOf('.');
  if (dot > 0) base.remove(dot);
  base.replace('_', ' ');
  base.trim();

  // "Interpret - Titel" oder "01 - Interpret - Titel" oder "01 - Titel"
  int d = base.indexOf(" - ");
  if (d > 0)
  {
    String a = base.substring(0, d);
    String t = base.substring(d + 3);
    bool number = true;
    for (size_t i = 0; i < a.length(); i++) if (!isDigit(a[i])) number = false;
    if (number)
    {
      int d2 = t.indexOf(" - ");
      if (d2 > 0) { _artist = t.substring(0, d2); _title = t.substring(d2 + 3); }
      else        { _title = t; }
    }
    else
    {
      _artist = a;
      _title  = t;
    }
  }
  else
  {
    _title = base;
  }
  utf8Truncate(_artist, 150);
  utf8Truncate(_title, 150);
}

String Mp3Source::icyTitle() const
{
  if (_artist.isEmpty()) return _title;
  return _artist + " - " + _title;
}

uint32_t Mp3Source::elapsedMs() const
{
  return _sampleRate ? (uint32_t)(_samples * 1000 / _sampleRate) : 0;
}


// ============================================================================
//  Frames lesen
// ============================================================================

/** Sorgt dafür, dass ab _bufPos mindestens need Bytes im Puffer stehen. */
bool Mp3Source::fill(size_t need)
{
  size_t have = _bufLen - _bufPos;
  if (have >= need) return true;
  if (_bufPos > 0)
  {
    memmove(_buf, _buf + _bufPos, have);
    _bufLen = have;
    _bufPos = 0;
  }
  while (_bufLen < need && _readPos < _audioEnd)
  {
    size_t want = std::min<size_t>(sizeof(_buf) - _bufLen, _audioEnd - _readPos);
    if (want == 0) break;
    int r = _file.read(_buf + _bufLen, want);
    if (r <= 0) { _readPos = _audioEnd; break; }   // Lesefehler: wie Dateiende behandeln
    _bufLen  += r;
    _readPos += r;
  }
  return _bufLen >= need;
}

/** Erster Frame mit Xing/Info/VBRI-Kennung: enthält keine Musik, nur die Länge. */
bool Mp3Source::checkInfoFrame(const uint8_t *p, const Mp3FrameInfo &f)
{
  bool   mpeg1 = (f.version == 3);
  size_t side  = mpeg1 ? (f.channels == 1 ? 17 : 32) : (f.channels == 1 ? 9 : 17);
  size_t off   = 4 + side + ((p[1] & 1) ? 0 : 2);   // +2 bei CRC

  if (off + 12 <= f.length && (memcmp(p + off, "Xing", 4) == 0 || memcmp(p + off, "Info", 4) == 0))
  {
    if (be32(p + off + 4) & 1)
      _durationMs = (uint32_t)((uint64_t)be32(p + off + 8) * f.samples * 1000 / f.sampleRate);
    return true;
  }
  if (36 + 18 <= f.length && memcmp(p + 36, "VBRI", 4) == 0)
  {
    _durationMs = (uint32_t)((uint64_t)be32(p + 36 + 14) * f.samples * 1000 / f.sampleRate);
    return true;
  }
  return false;
}

Mp3Source::Result Mp3Source::nextFrame(uint8_t *out, Mp3FrameInfo &fi)
{
  if (_offsets.empty()) return Result::NoFiles;

  // Bedienung ausführen
  if (_request != 0)
  {
    int r = _request;
    _request = 0;
    _started = true;
    _badInRow = 0;
    if (r == 2) openTrack(_cur);
    else        advance(r);
  }

  size_t scanned = 0;
  while (true)
  {
    if (!_file)
    {
      if (_badInRow > _offsets.size())               // jede Datei einmal probiert, keine spielbar
      {
        _badInRow = 0;
        return Result::NoFiles;
      }
      bool ok = _started ? advance(1) : openTrack(_cur);
      _started = true;
      if (!ok) { _badInRow++; continue; }
    }

    if (!fill(4))                                   // Stückende
    {
      if (_framesOut == 0) _badInRow++;
      closeTrack();
      continue;
    }

    Mp3FrameInfo f;
    if (parseMp3Header(_buf + _bufPos, f))
    {
      bool ok;
      if (_synced)
      {
        ok = fill(f.length);
      }
      else
      {
        // nach Synchronverlust: nur annehmen, wenn direkt dahinter ein
        // passender Header folgt (schützt vor zufälligen 0xFFE-Mustern)
        Mp3FrameInfo n;
        ok = fill(f.length + 4) &&
             parseMp3Header(_buf + _bufPos + f.length, n) && sameStream(f, n);
      }

      if (ok)
      {
        const uint8_t *p = _buf + _bufPos;
        if (_firstFrame)
        {
          _firstFrame = false;
          if (checkInfoFrame(p, f))
          {
            _bufPos += f.length;
            _synced = true;
            continue;
          }
        }

        if (_framesOut == 0 && _durationMs == 0 && f.bitrate)   // Länge bei CBR schätzen
        {
          uint32_t framePos = _readPos - (_bufLen - _bufPos);
          _durationMs = (uint32_t)((uint64_t)(_audioEnd - framePos) * 8 / f.bitrate);
        }

        memcpy(out, p, f.length);
        _bufPos += f.length;
        _synced = true;
        _framesOut++;
        _badInRow = 0;
        _samples += f.samples;
        _sampleRate = f.sampleRate;
        fi = f;
        return Result::Frame;
      }
    }

    // kein gültiger Frame an dieser Stelle: ein Byte weiter suchen
    _synced = false;
    _bufPos++;
    if (++scanned > 16384) return Result::Busy;     // loop() nicht zu lange blockieren
  }
}


// ============================================================================
//  Ordner mit MP3-Dateien (Auswahl des Musikordners, z.B. in Home Assistant)
// ============================================================================

/** Zählt die MP3s in dir und darunter; Ordner mit MP3s kommen nach out. */
static size_t collectFolders(const String &dir, int depth, std::vector<String> &out, size_t maxCount)
{
  String base = dir.endsWith("/") ? dir : dir + "/";
  DIR *d = opendir((String(VFS_ROOT) + base).c_str());
  if (!d) return 0;

  size_t mp3 = 0;
  std::vector<String> subdirs;
  struct dirent *e;
  while ((e = readdir(d)) != nullptr)
  {
    const char *name = e->d_name;
    if (name[0] == '.' || strncmp(name, "System Volume", 13) == 0) continue;
    if (e->d_type == DT_DIR)
    {
      if (depth < 4) subdirs.push_back(name);
      continue;
    }
    size_t n = strlen(name);
    if (n > 4 && strcasecmp(name + n - 4, ".mp3") == 0) mp3++;
  }
  closedir(d);

  size_t slot = out.size();
  if (depth > 0 && out.size() < maxCount) out.push_back(base.substring(0, base.length() - 1));   // vorläufig, ohne "/" am Ende
  bool added = out.size() > slot;

  for (auto &s : subdirs) mp3 += collectFolders(base + s, depth + 1, out, maxCount);
  if (added && mp3 == 0) out.erase(out.begin() + slot);   // keine MP3s hier oder darunter
  return mp3;
}

std::vector<String> findMusicFolders(size_t maxCount)
{
  std::vector<String> out;
  out.push_back("/");
  collectFolders("/", 0, out, maxCount);
  std::sort(out.begin() + 1, out.end(), lessNoCase);
  return out;
}
