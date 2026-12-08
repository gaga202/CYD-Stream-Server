/**
 * Datei    Mp3Source.h / Mp3Source.cpp
 *
 * Zweck    Liefert MP3-Frames von der SD-Karte, Datei für Datei, endlos im
 *          Kreis (Playlist = alle *.mp3 im Musikordner und seinen
 *          Unterordnern, alphabetisch oder gemischt).
 *
 *          Es wird nichts dekodiert. Die Klasse zerlegt den Datenstrom nur in
 *          einzelne MPEG-Audio-Frames (Layer III), damit
 *          - der Sender die Frames in Echtzeit ausgeben kann (Dauer je Frame
 *            ist aus dem Header bekannt),
 *          - nur echte Audiodaten gesendet werden: ID3v2-Tags am Anfang,
 *            ID3v1/APE-Tags am Ende, Xing/Info/VBRI-Kopfframes und Müll
 *            zwischen den Frames werden übersprungen. So gibt es beim
 *            Übergang zum nächsten Stück keine Störgeräusche im Radio.
 *
 *          Titel und Interpret kommen aus dem ID3v2-Tag (TIT2/TPE1), sonst aus
 *          dem ID3v1-Tag, sonst aus dem Dateinamen ("Interpret - Titel.mp3").
 */
#pragma once
#include <Arduino.h>
#include <FS.h>
#include <vector>

/** Eckdaten eines MP3-Frames (aus dem 4-Byte-Header). */
struct Mp3FrameInfo
{
  uint32_t header     = 0;
  uint16_t length     = 0;   // Bytes inkl. Header
  uint16_t samples    = 0;   // Samples pro Kanal: 1152 (MPEG-1) oder 576 (MPEG-2/2.5)
  uint32_t sampleRate = 0;   // Hz
  uint16_t bitrate    = 0;   // kbit/s
  uint8_t  channels   = 0;   // 1 = Mono, 2 = Stereo
  uint8_t  version    = 0;   // 3 = MPEG-1, 2 = MPEG-2, 0 = MPEG-2.5
};

/** Prüft einen Frame-Header (nur Layer III) und füllt fi. */
bool parseMp3Header(const uint8_t *p, Mp3FrameInfo &fi);

/**
 * Baut einen stummen Frame im gleichen Format wie "like" (gleiche Samplerate,
 * Bitrate, Kanäle), damit das Radio beim Pausieren nicht umschaltet.
 * out muss Mp3Source::MAX_FRAME Bytes groß sein. Liefert die Länge.
 */
size_t makeSilentFrame(const Mp3FrameInfo &like, uint8_t *out);

/**
 * Alle Ordner der SD-Karte (bis 4 Ebenen tief), in denen oder unter denen
 * MP3-Dateien liegen, sortiert. Erster Eintrag ist immer "/" (alles).
 * Höchstens maxCount Einträge.
 */
std::vector<String> findMusicFolders(size_t maxCount);


class Mp3Source
{
public:
  static const size_t MAX_FRAME = 1448;   // grösster Layer-III-Frame: 1441 Bytes
  static const size_t MAX_FILES = 3000;   // Obergrenze der Playlist (4 Byte RAM je Stück)

  enum class Result { Frame, Busy, NoFiles };

  /** Musikordner durchsuchen. Liefert false, wenn keine MP3-Datei da ist. */
  bool begin(fs::FS &fs, const String &dir, bool shuffle);

  /**
   * Ordner neu einlesen (z.B. nach FTP-Uploads), ohne das laufende Stück zu
   * unterbrechen. Liefert false, wenn danach keine MP3-Datei mehr da ist.
   */
  bool rescan(const String &dir);

  /**
   * Nächsten Frame nach out kopieren.
   *  Frame   - out/fi gefüllt
   *  Busy    - gerade keine Daten (es wird noch nach einem Frame gesucht),
   *            später erneut aufrufen
   *  NoFiles - keine abspielbare Datei vorhanden
   */
  Result nextFrame(uint8_t *out, Mp3FrameInfo &fi);

  // Bedienung (wird beim nächsten nextFrame() ausgeführt)
  void next();
  void prev();                 // in den ersten 3 s: voriges Stück, sonst Stück neu starten
  void setShuffle(bool on);
  bool shuffle() const { return _shuffle; }

  // Anzeige
  size_t        count() const      { return _offsets.size(); }
  size_t        position() const   { return _offsets.empty() ? 0 : _cur + 1; }
  const String &artist() const     { return _artist; }
  const String &title() const      { return _title; }
  String        icyTitle() const;  // "Interpret - Titel"
  uint32_t      elapsedMs() const;
  uint32_t      durationMs() const { return _durationMs; }
  uint32_t      trackVersion() const { return _trackVersion; }   // ändert sich bei jedem Stückwechsel

private:
  bool     scanToFile(const String &dir);
  void     scanDir(File &out, const String &dir, int depth, std::vector<uint32_t> &offsets);
  String   pathAt(size_t idx) const;
  void     buildOrder();
  bool     openTrack(size_t orderPos);
  void     closeTrack();
  bool     advance(int dir);
  bool     fill(size_t need);
  void     parseId3v2(const uint8_t *hdr);
  bool     checkInfoFrame(const uint8_t *p, const Mp3FrameInfo &f);
  void     titleFromFileName(const String &path);

  fs::FS              *_fs = nullptr;
  // Die Pfade stehen in LIST_PATH auf der SD-Karte (eine Zeile je Stück), im
  // RAM nur ihre Positionen in der Datei. 479 Pfade im RAM wären ca. 26 KB,
  // die dem WLAN-Treiber fehlen.
  std::vector<uint32_t> _offsets;    // Zeilenanfänge in LIST_PATH, sortiert
  String                _curPath;    // Pfad des geöffneten Stücks
  std::vector<uint16_t> _order;      // Abspielreihenfolge (Index in _offsets)
  size_t   _cur      = 0;            // Position in _order
  bool     _shuffle  = false;
  bool     _started  = false;
  int      _request  = 0;            // 0, +1 = weiter, -1 = zurück, 2 = neu starten
  size_t   _badInRow = 0;            // Stücke in Folge ohne einen einzigen Frame

  File     _file;
  uint32_t _audioEnd = 0;            // Dateiposition hinter den Audiodaten (vor ID3v1)
  uint32_t _readPos  = 0;            // nächste Leseposition in der Datei
  uint8_t  _buf[4096];
  size_t   _bufLen = 0, _bufPos = 0;
  bool     _synced = false;
  bool     _firstFrame = true;

  String   _artist, _title;
  uint64_t _samples      = 0;        // ausgegebene Samples im aktuellen Stück
  uint32_t _sampleRate   = 44100;
  uint32_t _framesOut    = 0;
  uint32_t _durationMs   = 0;
  uint32_t _trackVersion = 0;
};
