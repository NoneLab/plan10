#include <sys/stat.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* Largest possible 9P stat record, including its two-byte size field. */
#define STAT_CAPACITY (65535U + 2U)

struct _dirdesc {
    int fd;
    size_t pos, end;
    off_t offset;
    struct dirent entry;
    unsigned char data[STAT_CAPACITY];
};

static unsigned
get16(const unsigned char *p)
{
    return p[0] | (unsigned)p[1] << 8;
}

static uint64_t
get64(const unsigned char *p)
{
    uint64_t value = 0;
    unsigned i;
    for (i = 0; i < 8; ++i)
        value |= (uint64_t)p[i] << (i * 8);
    return value;
}

DIR *
opendir(const char *path)
{
    DIR *dir = calloc(1, sizeof(*dir));
    if (!dir)
        return NULL;
    dir->fd = open(path, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (dir->fd < 0) {
        int saved = errno;
        free(dir);
        errno = saved;
        return NULL;
    }
    return dir;
}
DEF_STRONG(opendir);

struct dirent *
readdir(DIR *dir)
{
    const unsigned char *p;
    size_t n, pos, i, name;
    ssize_t got;
    if (!dir) {
        errno = EBADF;
        return NULL;
    }
    if (dir->pos == dir->end) {
        got = read(dir->fd, dir->data, sizeof(dir->data));
        if (got <= 0)
            return NULL;
        dir->pos = 0;
        dir->end = (size_t)got;
    }
    p = dir->data + dir->pos;
    if (dir->end - dir->pos < 2)
        goto malformed;
    n = get16(p) + 2U;
    if (n < 49 || n > dir->end - dir->pos)
        goto malformed;
    pos = 41;
    name = get16(p + pos);
    for (i = 0; i < 4; ++i) {
        size_t len;
        if (n - pos < 2)
            goto malformed;
        len = get16(p + pos);
        pos += 2;
        if (len > n - pos)
            goto malformed;
        pos += len;
    }
    if (pos != n || name == 0 || memchr(p + 43, 0, name))
        goto malformed;
    dir->pos += n;
    dir->offset += n;
    if (name >= sizeof(dir->entry.d_name)) {
        errno = EOVERFLOW;
        return NULL;
    }
    memset(&dir->entry, 0, sizeof(dir->entry));
    dir->entry.d_fileno = (ino_t)get64(p + 13);
    dir->entry.d_off = dir->offset;
    dir->entry.d_namlen = name;
    dir->entry.d_reclen = (offsetof(struct dirent, d_name) + name + 1 + 7) & ~7U;
    dir->entry.d_type = (p[8] & 0x80) ? DT_DIR : DT_UNKNOWN;
    memcpy(dir->entry.d_name, p + 43, name);
    return &dir->entry;

malformed:
    dir->pos = dir->end;
    errno = EIO;
    return NULL;
}
DEF_STRONG(readdir);

int
dirfd(DIR *dir)
{
    if (!dir) {
        errno = EBADF;
        return -1;
    }
    return dir->fd;
}
DEF_STRONG(dirfd);

int
closedir(DIR *dir)
{
    int ret, saved;
    if (!dir) {
        errno = EBADF;
        return -1;
    }
    ret = close(dir->fd);
    saved = errno;
    free(dir);
    errno = saved;
    return ret;
}
DEF_STRONG(closedir);
