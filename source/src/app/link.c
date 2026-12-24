#include "link.h"
#include "board.h"
#include <string.h>

static char *put_int(char *p, int32_t v)
{
  char b[10];
  uint8_t n = 0U;
  uint32_t u = v < 0 ? 0U - (uint32_t)v : (uint32_t)v;

  if (v < 0) *p++ = '-';
  do {
    b[n++] = (char)('0' + u % 10U);
    u /= 10U;
  } while (u != 0U);
  while (n != 0U) *p++ = b[--n];
  return p;
}

bool link_send(char name, const int32_t *v, uint8_t count)
{
  static const char hex[] = "0123456789ABCDEF";
  char line[BOARD_UART_LINE];
  char *p = line;
  const char *q;
  uint8_t sum = 0U;

  if (board_uart_busy()) return false;
  *p++ = '$';
  *p++ = name;
  *p++ = ',';
  *p++ = '1';
  while (count-- != 0U && p < line + sizeof(line) - 17U) {   /* ",-2147483648" and "*XX\n" */
    *p++ = ',';
    p = put_int(p, *v++);
  }
  for (q = line + 1; q < p; ++q) sum ^= (uint8_t)*q;
  *p++ = '*';
  *p++ = hex[sum >> 4];
  *p++ = hex[sum & 15U];
  *p++ = '\n';
  board_uart_send(line, (uint16_t)(p - line));
  return true;
}

static uint8_t hex_digit(char c)
{
  if (c >= '0' && c <= '9') return (uint8_t)(c - '0');
  if (c >= 'A' && c <= 'F') return (uint8_t)(c - 'A' + 10);
  return 0xFFU;
}

static bool parse(char *line, uint8_t len, link_msg_t *msg)
{
  uint8_t sum = 0U;
  uint8_t used = 0U;
  uint8_t i;
  char *p = line;

  if (len < 5U || line[len - 3U] != '*') return false;
  for (i = 0U; i < len - 3U; ++i) sum ^= (uint8_t)line[i];
  if (hex_digit(line[len - 2U]) != (sum >> 4) || hex_digit(line[len - 1U]) != (sum & 15U)) return false;
  line[len - 3U] = '\0';

  memset(msg, 0, sizeof(*msg));
  while (true) {
    if (*p >= 'A' && *p <= 'Z' && msg->count == 0U) {
      while (*p >= 'A' && *p <= 'Z') {
        if (used >= sizeof(msg->name) - 1U) return false;
        msg->name[used++] = *p++;
      }
    } else {
      bool minus = *p == '-';
      uint32_t v = 0U;
      uint8_t digits = 0U;

      if (minus) ++p;
      while (*p >= '0' && *p <= '9') {
        if (++digits > 10U) return false;
        v = v * 10U + (uint32_t)(*p++ - '0');
      }
      if (digits == 0U || v > 0x7FFFFFFFUL || msg->count >= 4U) return false;
      msg->arg[msg->count++] = minus ? -(int32_t)v : (int32_t)v;
    }
    if (*p == '\0') return used != 0U;
    if (*p++ != ',') return false;
  }
}

bool link_receive(link_msg_t *msg)
{
  static char line[48];
  static uint8_t len = 0xFFU;       /* 0xFF: waiting for "$" */
  uint8_t c;

  while (board_uart_read(&c)) {
    if (c == '$') {
      len = 0U;
    } else if (len == 0xFFU || c == '\r') {
      continue;
    } else if (c != '\n') {
      if (len < sizeof(line)) line[len++] = (char)c;
      else len = 0xFFU;
    } else {
      uint8_t n = len;

      len = 0xFFU;
      if (parse(line, n, msg)) return true;
    }
  }
  return false;
}
