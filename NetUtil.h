/**
 * Datei    NetUtil.h
 *
 * Zweck    Zustand einer TCP-Verbindung zuverlässig prüfen.
 *
 *          WiFiClient::connected() wertet errno auch dann aus, wenn recv()
 *          gar keinen Fehler gemeldet hat, und liefert dadurch zufällig
 *          falsche Ergebnisse (veraltetes errno). Hier wird stattdessen ein
 *          Byte mit MSG_PEEK gelesen, ohne es aus dem Puffer zu nehmen.
 */
#pragma once
#include <lwip/sockets.h>
#include <errno.h>

enum class SockState { Data, Idle, Closed, Error };

inline SockState socketState(int fd)
{
  if (fd < 0) return SockState::Error;
  uint8_t b;
  int r = ::recv(fd, &b, 1, MSG_PEEK | MSG_DONTWAIT);
  if (r > 0) return SockState::Data;            // Daten liegen bereit
  if (r == 0) return SockState::Closed;         // Gegenstelle hat sauber geschlossen
  if (errno == EAGAIN || errno == EWOULDBLOCK) return SockState::Idle;
  return SockState::Error;
}

/** Nicht blockierend senden: >0 gesendet, 0 = Puffer voll, -1 = Verbindung kaputt. */
inline int socketSend(int fd, const uint8_t *p, size_t n)
{
  if (fd < 0) return -1;
  int r = ::send(fd, p, n, MSG_DONTWAIT);
  if (r > 0) return r;
  if (r == 0) return 0;
  if (errno == EAGAIN || errno == EWOULDBLOCK || errno == ENOMEM) return 0;
  return -1;
}

/** Nicht blockierend lesen: >0 gelesen, 0 = gerade nichts da, -1 = geschlossen, -2 = Fehler. */
inline int socketRecv(int fd, uint8_t *p, size_t n)
{
  if (fd < 0) return -2;
  int r = ::recv(fd, p, n, MSG_DONTWAIT);
  if (r > 0) return r;
  if (r == 0) return -1;
  if (errno == EAGAIN || errno == EWOULDBLOCK) return 0;
  return -2;
}
