#define _GNU_SOURCE

#include "program.h"


#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <errno.h>
#include <string.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <netdb.h>

// Imports
extern int uring_run(int sfd, void *rpool, void *file, size_t file_size);

// Public Globals
int G_exit = 0;

// Public Functions
int main(void);

// Private Globals
// None

// Private Functions
static int bind_socket(int *fd, const char *ip, const char *port);

// Implementation

int main(void) {
  int _return = 0;
  int sfd = -1;
  int ffd = -1;
  void *pool = MAP_FAILED;
  void *html = MAP_FAILED;
  struct stat sb;
  
  //
  // Allocate Initial Pool
  // 
  pool = mmap(NULL, RPOOL_SIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  if (pool == MAP_FAILED)
    RAISEP("Failed to allocate initial pool, consider chaning the configuration!");

  //
  // Memory Map the file
  // 
  ffd = open("./html/index.html", O_RDONLY);
  if (ffd == -1)
    RAISEP("Failed to open file `./html/index.html`!");

  if (fstat(ffd, &sb) == -1)
    RAISEP("Failed to fstat the opened file!");
  if (sb.st_size == 0)
    RAISEP("A filesize of zero???");

  html = mmap(NULL, sb.st_size, PROT_READ, MAP_PRIVATE, ffd, 0);
  if (html == MAP_FAILED)
    RAISEP("Failed to memory map the given file!");

  //
  // Bind Socket
  // 
  RUN(bind_socket(&sfd, "127.0.0.1", "8080"));

  //
  // Run URING
  // 
  RUN(uring_run(sfd, pool, html, sb.st_size));

_error:
  if (pool != MAP_FAILED) munmap(pool, RPOOL_SIZE);
  if (html != MAP_FAILED) munmap(html, sb.st_size);
  if (sfd != -1) close(sfd);
  if (ffd != -1) close(ffd);
_fatal:
  return _return;
}

static int bind_socket(int *fd, const char *ip, const char *port) {
  int _return = 0;
  int sfd = -1;
  struct addrinfo hints, *res = NULL;

  memset(&hints, 0, sizeof(hints));
  hints.ai_family   = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;
  hints.ai_flags    = AI_PASSIVE;

  int err = getaddrinfo(ip, port, &hints, &res);
  if (err) RAISEP("getaddrinfo: %s", gai_strerror(err));

  sfd = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
  if (sfd == -1) RAISEP("socket: %s", strerror(errno));

  int opt = 1;
  if (setsockopt(sfd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) == -1)
    RAISEP("setsockopt SO_REUSEADDR: %s", strerror(errno));

  if (bind(sfd, res->ai_addr, res->ai_addrlen) < 0)
    RAISEP("bind: %s", strerror(errno));

  if (listen(sfd, SOMAXCONN) == -1)
    RAISEP("listen: %s", strerror(errno));

  *fd = sfd;
  sfd = -1;

_error:
  if (res) freeaddrinfo(res);
  if (sfd != -1) close(sfd);
  return _return;
}

