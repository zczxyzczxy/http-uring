#define _GNU_SOURCE

#include "program.h"

#include <sys/mman.h>

#include <liburing.h>

//
// Ring depth must comfortably exceed the number of in-flight SQEs at peak.
// At 8192 connections each needing recv + provide_buffers + send = 3 SQEs,
// 8192 gives headroom without thrashing the submit path.
//
#define CONFIG_URING_RING_DEPTH 8192

// Imports
extern int G_exit;
extern int http_parse(http_request_t *req, const char *buf, size_t len);

// Public Globals
// None

// Public Functions
int uring_run(int sfd, void *rpool, void *file, size_t file_size);

// Private Globals
// None

// Private Functions
// None

// Implementation

int uring_run(int sfd, void *rpool, void *file, size_t file_size) {
  int _return = 0;
  struct io_uring ring;
  struct io_uring_sqe *sqe;
  struct io_uring_cqe *cqe;

  //
  // Initialize ring
  //
  if (io_uring_queue_init(CONFIG_URING_RING_DEPTH, &ring, 0) < 0)
    BAIL("io_uring_queue_init");

  //
  // Provide initial buffer pool
  //
  sqe = io_uring_get_sqe(&ring);
  if (!sqe) RAISEP("SQ ring full (provide_buffers)");

  io_uring_prep_provide_buffers(sqe, rpool, RBUF_SIZE, RBUF_COUNT, 0, 0);
  io_uring_sqe_set_data64(sqe, UINT64_MAX);
  io_uring_submit(&ring);

  if (io_uring_wait_cqe(&ring, &cqe) < 0)
    RAISEP("io_uring_wait_cqe (provide_buffers)");
  if (cqe->res < 0)
    RAISEP("PROVIDE_BUFFERS failed: %s", strerror(-cqe->res));
  io_uring_cqe_seen(&ring, cqe);

  //
  // Kick off multishot accept
  //
  sqe = io_uring_get_sqe(&ring);
  if (!sqe) RAISEP("SQ ring full (accept)");

  io_uring_prep_multishot_accept(sqe, sfd, NULL, NULL, 0);
  uring_ud_t ud = { .op = IOC_ACCEPT, .fd = sfd };
  io_uring_sqe_set_data64(sqe, ud.raw);
  io_uring_submit(&ring);

  //
  // Event loop
  //
  while (!G_exit) {
    struct __kernel_timespec ts = { .tv_sec = 1, .tv_nsec = 0 };

    int r = io_uring_wait_cqe_timeout(&ring, &cqe, &ts);
    if (r == -ETIME || r == -EINTR) continue;
    if (r < 0) RAISEP("io_uring_wait_cqe_timeout");

    unsigned head;
    unsigned count    = 0;
    int need_submit   = 0;

    io_uring_for_each_cqe(&ring, head, cqe) {
      ++count;

      uring_ud_t ud  = { .raw = cqe->user_data };
      int res         = cqe->res;
      uint32_t flags  = cqe->flags;

      if (ud.raw == UINT64_MAX)
        continue;

      if (res < 0) {
        if (ud.op == IOC_ACCEPT) {
          //
          // Accept errors (e.g. EMFILE, ENFILE) are transient — re-arm
          // the multishot accept instead of killing the server.
          //
          sqe = io_uring_get_sqe(&ring);
          if (sqe) {
            io_uring_prep_multishot_accept(sqe, sfd, NULL, NULL, 0);
            uring_ud_t aud = { .op = IOC_ACCEPT, .fd = sfd };
            io_uring_sqe_set_data64(sqe, aud.raw);
            need_submit = 1;
          }
          continue;
        }
        if (ud.op == IOC_RECV)
          close(ud.fd);
        continue;
      }

      switch (ud.op) {

      case IOC_ACCEPT: {
        int cfd = res;

        //
        // Prepare recv
        //
        struct io_uring_sqe *recv_sqe = io_uring_get_sqe(&ring);
        if (!recv_sqe) {
          WARNING("SQ ring full (recv fd=%d)", cfd);
          close(cfd);
          break;
        }

        io_uring_prep_recv(recv_sqe, cfd, NULL, RBUF_SIZE, 0);
        recv_sqe->buf_group = 0;
        recv_sqe->flags |= IOSQE_BUFFER_SELECT;

        uring_ud_t rud = { .fd = cfd, .op = IOC_RECV };
        io_uring_sqe_set_data64(recv_sqe, rud.raw);

        //
        // If accept multishot ended, re-arm it
        //
        if (!(flags & IORING_CQE_F_MORE)) {
          sqe = io_uring_get_sqe(&ring);
          if (!sqe) RAISEP("SQ ring full (accept re-arm)");

          io_uring_prep_multishot_accept(sqe, sfd, NULL, NULL, 0);
          uring_ud_t aud = { .op = IOC_ACCEPT, .fd = sfd };
          io_uring_sqe_set_data64(sqe, aud.raw);
        }

        need_submit = 1;
      } break;

      case IOC_RECV: {
        if (res == 0) {
          close(ud.fd);
          break;
        }

        if (!(flags & IORING_CQE_F_BUFFER)) {
          WARNING("recv without buffer flag, closing fd=%d", ud.fd);
          close(ud.fd);
          break;
        }

        int bid = (flags >> IORING_CQE_BUFFER_SHIFT);
        ud.bid  = (int16_t)bid;

        //
        // Parse HTTP request
        //
        const char *rbuf = (const char *)rpool + (size_t)bid * RBUF_SIZE;
        http_request_t req = {0};

        int parse_ok = (http_parse(&req, rbuf, (size_t)res) == RUN_STATUS_OK);

        //
        // Recycle the buffer pool slot regardless of parse outcome so the
        // slot is never permanently leaked.
        //
        struct io_uring_sqe *rb_sqe = io_uring_get_sqe(&ring);
        if (rb_sqe) {
          void *buf = (char *)rpool + (size_t)bid * RBUF_SIZE;
          io_uring_prep_provide_buffers(rb_sqe, buf, RBUF_SIZE, 1, 0, bid);
          io_uring_sqe_set_data64(rb_sqe, UINT64_MAX);
          need_submit = 1;
        }

        if (!parse_ok) {
          close(ud.fd);
          break;
        }

        //
        // Prepare send.
        //
        // send_zc avoids copying the file buffer into kernel space on every
        // response. The kernel pins the pages and releases them once the
        // data is on the wire, signalled by a second NOTIF CQE.
        //
        struct io_uring_sqe *send_sqe = io_uring_get_sqe(&ring);
        if (!send_sqe) {
          WARNING("SQ ring full (send fd=%d)", ud.fd);
          close(ud.fd);
          break;
        }

        io_uring_prep_send_zc(send_sqe, ud.fd, file, file_size, 0, 0);

        uring_ud_t sud = { .fd = ud.fd, .op = IOC_SEND };
        io_uring_sqe_set_data64(send_sqe, sud.raw);

        need_submit = 1;
      } break;

      case IOC_SEND: {
        //
        // send_zc produces two CQEs per operation: the send result and a
        // NOTIF CQE once the kernel has finished with the buffer. Only close
        // the fd on the first one — closing on NOTIF would hit a recycled fd.
        //
        if (!(flags & IORING_CQE_F_NOTIF))
          close(ud.fd);
      } break;
      }
    }

    //
    // Advance CQ in bulk
    //
    io_uring_cq_advance(&ring, count);

    //
    // Submit pending SQEs
    //
    if (need_submit)
      io_uring_submit(&ring);
  }

_error:
  io_uring_queue_exit(&ring);
_fatal:
  return _return;
}
