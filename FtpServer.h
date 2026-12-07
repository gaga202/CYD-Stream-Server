/**
 * Datei    FtpServer.h / FtpServer.cpp
 *
 * Zweck    Kleiner FTP-Server für die SD-Karte (Port 21), damit Musik und
 *          config.txt ohne Ausbau der Karte gewechselt werden können.
 *
 *          - nur Passive Mode (PASV/EPSV), Datenport 50021
 *          - eine Verbindung gleichzeitig (in FileZilla: Servermanager ->
 *            Übertragungseinstellungen -> "Anzahl der Verbindungen
 *            begrenzen" auf 1 setzen)
 *          - nicht blockierend: Jeder loop()-Durchlauf überträgt nur ein
 *            Stück (max. 8 KB), damit der Livestream im Takt bleibt
 *          - Befehle: USER PASS SYST FEAT OPTS PWD CWD CDUP TYPE MODE STRU
 *            NOOP PASV EPSV LIST NLST MLSD RETR STOR APPE REST DELE MKD
 *            RMD RNFR RNTO SIZE MDTM ABOR QUIT
 *          - Dateinamen in UTF-8
 *
 *          Nach Änderungen (Upload, Löschen, Umbenennen) meldet
 *          takeChanged() das einmal, sobald einige Sekunden Ruhe ist. Dann
 *          wird die Playlist neu eingelesen.
 */
#pragma once
#include <Arduino.h>
#include <WiFi.h>
#include <FS.h>

class FtpServer
{
public:
  void begin(fs::FS &fs, const String &user, const String &password);
  void loop();
  bool active() const { return _session; }
  bool takeChanged(uint32_t quietMs);   // true (einmal), wenn Dateien geändert wurden und seit quietMs Ruhe ist

private:
  static const uint16_t CTRL_PORT = 21;
  static const uint16_t DATA_PORT = 50021;
  static const uint32_t IDLE_TIMEOUT_MS = 300000;   // 5 min ohne Befehl -> trennen
  static const uint32_t DATA_TIMEOUT_MS = 10000;    // so lange auf die Datenverbindung warten
  static const size_t   BUDGET = 8192;              // Bytes je loop()-Durchlauf

  enum class Xfer : uint8_t { None, List, Nlst, Mlsd, Retr, Stor };

  void   reply(int code, const String &text);
  void   handleLine(String line);
  void   command(const String &cmd, const String &arg);
  String resolve(const String &arg) const;
  void   startTransfer(Xfer t);
  void   runTransfer();
  void   endTransfer(int code, const char *text);
  void   closeControl();
  bool   fillListing();
  bool   ctrlAlive();
  void   closeData();
  void   changed();

  fs::FS    *_fs = nullptr;
  WiFiServer _ctrlServer{CTRL_PORT, 2};
  WiFiServer _dataServer{DATA_PORT, 1};
  WiFiClient _ctrl, _data;

  String   _user, _password;
  String   _cwd = "/";
  String   _line;
  String   _renameFrom;
  bool     _userOk = false, _loggedIn = false;
  int      _failedLogins = 0;
  uint32_t _lastActivity = 0;
  bool     _pasv = false;
  bool     _session = false;          // Steuerverbindung offen
  bool     _dataOpen = false;         // Datenverbindung angenommen

  Xfer     _xfer = Xfer::None;
  bool     _xferStarted = false;
  uint32_t _xferRequested = 0;
  String   _xferPath;
  File     _file, _dir;
  uint32_t _restOffset = 0;
  uint8_t  _buf[4096];
  size_t   _bufLen = 0, _bufPos = 0;

  bool     _changed = false;
  uint32_t _lastChange = 0;
};
