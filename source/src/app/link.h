#ifndef LINK_H
#define LINK_H

#include <stdbool.h>
#include <stdint.h>

/* Lines to and from the ESP8266, see esphome/PROTOCOL.md. */
typedef struct {
  char name[8];         /* the words glued together: "N", "CCHG", "CSET" */
  int32_t arg[4];
  uint8_t count;
} link_msg_t;

/* Sends "$name,1,v0,v1,...*XX". False while the previous line is still going out. */
bool link_send(char name, const int32_t *v, uint8_t count);
/* Gives the next correct line, false when there is none. */
bool link_receive(link_msg_t *msg);

#endif
