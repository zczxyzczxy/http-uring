#define _GNU_SOURCE

#include "program.h"

#include <sys/mman.h>

#include <liburing.h>

#define CONFIG_URING_RING_DEPTH 1024

// Imports
extern int G_exit;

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
        unsigned count = 0;
        int need_submit = 0;

        io_uring_for_each_cqe(&ring, head, cqe) {
            ++count;

            uring_ud_t ud = { .raw = cqe->user_data };
            int res       = cqe->res;
            uint32_t flags = cqe->flags;

            if (ud.raw == UINT64_MAX)
                continue;

            if (res < 0) {
                if (ud.op == IOC_ACCEPT)
                    BAIL("multishot accept error");
                if (ud.op == IOC_RECV)
                    close(ud.fd);
                continue;
            }

            switch (ud.op) {

            case IOC_ACCEPT: {
                int cfd = res;

                // Prepare recv
                struct io_uring_sqe *sqe = io_uring_get_sqe(&ring);
                if (!sqe) {
                    WARNING("SQ ring full (recv fd=%d)", cfd);
                    close(cfd);   // FIXED
                    break;
                }

                io_uring_prep_recv(sqe, cfd, NULL, RBUF_SIZE, 0);
                sqe->buf_group = 0;
                sqe->flags |= IOSQE_BUFFER_SELECT;

                uring_ud_t rud = { .fd = cfd, .op = IOC_RECV };
                io_uring_sqe_set_data64(sqe, rud.raw);

                // If accept multishot ended, re-arm it
                if (!(flags & IORING_CQE_F_MORE)) {
                    sqe = io_uring_get_sqe(&ring);
                    if (!sqe) RAISEP("SQ ring full (accept)");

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
                ud.bid = (int16_t)bid;

                // Prepare send
                struct io_uring_sqe *sqe = io_uring_get_sqe(&ring);
                if (!sqe) {
                    WARNING("SQ ring full (send fd=%d)", ud.fd);
                    close(ud.fd);
                    break;
                }

                io_uring_prep_send_zc(sqe, ud.fd, file, file_size, 0, 0);

                uring_ud_t sud = { .fd = ud.fd, .op = IOC_SEND, .bid = ud.bid };
                io_uring_sqe_set_data64(sqe, sud.raw);

                need_submit = 1;
            } break;

            case IOC_SEND: {
                int bid = ud.bid;

                if (bid >= 0) {
                    struct io_uring_sqe *sqe = io_uring_get_sqe(&ring);
                    if (!sqe) {
                        WARNING("SQ ring full (re-provide buffer=%d)", bid);
                    } else {
                        void *buf = (char *)rpool + (size_t)bid * RBUF_SIZE;
                        io_uring_prep_provide_buffers(sqe, buf, RBUF_SIZE, 1, 0, bid);
                        io_uring_sqe_set_data64(sqe, UINT64_MAX);
                        need_submit = 1;
                    }
                }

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

