#ifndef P9_POSIXTTY_H
#define P9_POSIXTTY_H

/*
 * Local console compatibility ABI. The values match the public lib10c
 * termios interface; the kernel never includes the OpenBSD tty headers.
 * /dev/tty is an opt-in view of the existing physical console.
 */
enum {
    P9_TTY_GETATTR,
    P9_TTY_SETATTR,
    P9_TTY_GETPGRP,
    P9_TTY_SETPGRP,

    P9_CONS_QID = 2,
    P9_TTY_QID = 24,

    P9_VEOF = 0,
    P9_VEOL = 1,
    P9_VERASE = 3,
    P9_VKILL = 5,
    P9_VINTR = 8,
    P9_VQUIT = 9,
    P9_VSUSP = 10,
    P9_VMIN = 16,
    P9_VTIME = 17,
    P9_NCCS = 20,
    P9_VDISABLE = 255,

    P9_INLCR = 0x0040,
    P9_IGNCR = 0x0080,
    P9_ICRNL = 0x0100,
    P9_OPOST = 0x0001,
    P9_ONLCR = 0x0002,
    P9_CS8 = 0x0300,
    P9_CREAD = 0x0800,
    P9_ECHOE = 0x0002,
    P9_ECHOK = 0x0004,
    P9_ECHO = 0x0008,
    P9_ECHONL = 0x0010,
    P9_ISIG = 0x0080,
    P9_ICANON = 0x0100,
    P9_TOSTOP = 0x00400000,
    P9_TCSANOW = 0,
    P9_TCSADRAIN = 1,
    P9_TCSAFLUSH = 2,
};

#define P9_NOFLSH 0x80000000U
#define P9_TTY_SPEED 115200

typedef struct P9Termios P9Termios;
struct P9Termios {
    unsigned int iflag;
    unsigned int oflag;
    unsigned int cflag;
    unsigned int lflag;
    unsigned char cc[P9_NCCS];
    int ispeed;
    int ospeed;
};

#endif
