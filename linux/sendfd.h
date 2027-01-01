/* sendfd.h - open files sent to another process of livewall along with a message. */
#pragma once
#include <string.h>
#include <sys/socket.h>

/* Sends n open files along with h. ctl: room for them, CMSG_SPACE(n * sizeof(int)), which h keeps pointing at. */
static inline void message_files(struct msghdr *h, char *ctl, const int *fds, int n)
{
    size_t size = (size_t)n * sizeof(int);
    h->msg_control = ctl;
    h->msg_controllen = CMSG_SPACE(size);
    struct cmsghdr *c = CMSG_FIRSTHDR(h);
    c->cmsg_level = SOL_SOCKET;
    c->cmsg_type = SCM_RIGHTS;
    c->cmsg_len = CMSG_LEN(size);
    memcpy(CMSG_DATA(c), fds, size);
}
