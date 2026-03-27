#include "program.h"

// Imports
// None

// Public Globals
// None

// Public Functions
int http_parse(http_request_t *req, const char *buf, size_t len);

// Private Globals
// None

// Private Functions
static uint8_t http_parse_method(const char *buf, size_t len, size_t *consumed);

// Implementation

int http_parse(http_request_t *req, const char *buf, size_t len) {
  int _return = 0;
  size_t i = 0;
  size_t path_start = 0;

  //
  // Parse method
  //
  req->method = http_parse_method(buf, len, &i);
  if (req->method == HTTP_METHOD_UNKNOWN)
    RAISE();
  if (i >= len || buf[i] != ' ')
    RAISE();
  ++i;

  //
  // Parse path — points directly into the receive buffer, zero-copy
  //
  path_start = i;
  while (i < len && buf[i] != ' ' && buf[i] != '\r' && buf[i] != '\n')
    ++i;

  req->path   = (char *)(buf + path_start);
  req->path_len = i - path_start;
  if (req->path_len == 0)
    RAISE();

_error:
// _fatal:
  return _return;
}

static uint8_t http_parse_method(const char *buf, size_t len, size_t *consumed) {
  static const struct {
    const char *name;
    size_t   nlen;
    uint8_t   method;
  } table[] = {
    { "GET", 3, HTTP_METHOD_GET  },
    { "HEAD", 4, HTTP_METHOD_HEAD  },
    { "POST", 4, HTTP_METHOD_POST  },
    { "PUT", 3, HTTP_METHOD_PUT  },
    { "DELETE", 6, HTTP_METHOD_DELETE },
  };
  size_t i = 0;

  for (i = 0; i < sizeof(table) / sizeof(table[0]); i++) {
    if (len >= table[i].nlen && memcmp(buf, table[i].name, table[i].nlen) == 0) {
      *consumed = table[i].nlen;
      return table[i].method;
    }
  }

  return HTTP_METHOD_UNKNOWN;
}

