#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <unistd.h>
#include <sys/socket.h>

#define RBUF_SIZE  (1 << 12)
#define RBUF_COUNT 4096
#define RPOOL_SIZE (RBUF_SIZE * RBUF_COUNT)

#define RUN_STATUS_OK    0
#define RUN_STATUS_ERR   1
#define RUN_STATUS_FATAL -1

#define IS_RUN_STATUS_OK(status)    (status == 0)
#define IS_RUN_STATUS_ERR(status)   (status == RUN_STATUS_ERR)
#define IS_RUN_STATUS_FATAL(status) (status == RUN_STATUS_FATAL)

#define RUN(func) do { \
    _return = (func); \
    if (IS_RUN_STATUS_ERR(_return))   goto _error; \
    if (IS_RUN_STATUS_FATAL(_return)) goto _fatal; \
  } while (0);

#define EXIT(status) do { \
    _return = status; \
    goto _error; \
  } while (0);

#define EXITF(status) do { \
    _return = status; \
    goto _fatal; \
  } while (0);

#define RAISE() do { \
    _return = RUN_STATUS_ERR; \
    goto _error; \
  } while (0);

#define RAISEP(msg, ...) do { \
    printf("ERROR: [%s:%d] in '%s'" msg "\n", __FILE__, __LINE__, __FUNCTION__, ##__VA_ARGS__); \
    _return = RUN_STATUS_ERR; \
    goto _error; \
  } while (0);

#define BAIL(msg) do { \
    ssize_t unused = write(STDERR_FILENO, "[" __FILE__ "] FATAL: " msg "\n", strlen("[" __FILE__ "] FATAL: " msg "\n")); \
    (void)unused; \
    _return = RUN_STATUS_FATAL; \
    goto _fatal; \
  } while (0);

#define WARNING(msg, ...) \
    do { \
        fprintf(stderr, "WARNING [%s:%d] in %s: " msg "\n", __FILE__, __LINE__, __func__, ##__VA_ARGS__); \
    } while (0)

union uring_ud {
  uint64_t raw;
  struct {
    int32_t fd;
    uint16_t bid;
    uint8_t op;
    uint8_t _pad;
  };
};
typedef union uring_ud uring_ud_t;

#define IOC_ACCEPT  0
#define IOC_RECV    1
#define IOC_SEND    2
#define IOC_CONNECT 3

#define HTTP_METHOD_UNKNOWN 0
#define HTTP_METHOD_GET     1
#define HTTP_METHOD_HEAD    2
#define HTTP_METHOD_POST    3
#define HTTP_METHOD_PUT     4
#define HTTP_METHOD_DELETE  5

struct http_request {
    uint8_t  method;
    char    *path;      // points into the receive buffer, not null-terminated
    size_t   path_len;
};
typedef struct http_request http_request_t;

