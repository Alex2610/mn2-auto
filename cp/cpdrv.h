/* SPDX-License-Identifier: GPL-3.0-only */
/* cpdrv.h: what cpdrv.dll (device CPD1:) understands. First step towards CarPlay over the cable: it asks an iPhone questions, chooses its CarPlay configuration and opens the usbmux and network pipes. All numbers are 32 bit */
#ifndef CPDRV_H
#define CPDRV_H
#define CPD_VERSION  0x00222000     /* -> version */
#define CPD_THIS     0x00080000
#define CPD_CHECK    0x00222004     /* -> CpdCheck. Is this the USBware that we know? Changes nothing */
#define CPD_REGISTER 0x00222008     /* -> rc. Only works after a good CPD_CHECK */
#define CPD_STATE    0x0022200C     /* -> CpdState */
#define CPD_CONTROL  0x00222010     /* 8 bytes setup -> rc + data. Only the requests in allowed() */
#define CPD_OUT      0x00222014     /* data (1 to CPD_BLOCK) -> rc, bytes sent */
#define CPD_IN       0x00222018     /* length, timeout in ms -> rc, bytes, data */
#define CPD_RELEASE  0x0022201C     /* stops transfers and gives the pipes back */
#define CPD_CHOOSE   0x0022202C     /* index of the configuration, usbmux interface, its IN and OUT endpoint -> rc, result of choosing, of opening IN, of opening OUT */
#define CPD_NET      0x00222030     /* network data interface, alternate setting, its IN and OUT endpoint, control interface, its interrupt endpoint -> rc, result of switching, of opening IN, OUT, notifications. After CPD_CHOOSE */
#define CPD_NOTE     0x00222044     /* timeout in ms -> rc, bytes, one notification of the network (up to 16 bytes) */
#define CPD_NET_IN   0x00222034     /* like CPD_IN, from the network */
#define CPD_NET_OUT  0x00222038     /* timeout in ms, data -> rc, bytes sent. The iPhone takes nothing before the CarPlay session has been asked for */
#define CPD_BLOCK 4096
#define CPD_KICK     0x0022203C     /* -> CpdKick. Call it every 20 ms while transfers wait: finds the ones whose end USBware has missed */
#define CPD_TRACE    0x00222040     /* -> CpdTrace: the first and the last transfers of the network */
#define CPD_TRACED 48
#define CPD_LOG      0x00222020     /* -> count, then CPD_SEEN entries of CpdProbe */
#define CPD_MAX 1024                /* longest answer to a control request */
#define CPD_SEEN 48
#define CPD_GONE 0xFFFF0010u        /* own error numbers: iPhone not there, */
#define CPD_BUSY 0xFFFF0011u        /* a request is running, */
#define CPD_NOREQ 0xFFFF0012u       /* no request object, */
#define CPD_NOIF 0xFFFF0014u        /* configuration chosen, but the interface is not there, */
#define CPD_REFUSED 0xFFFF0013u     /* not allowed */
typedef struct { unsigned ok, bad, found; } CpdCheck;
typedef struct { unsigned here, change, attaches, detaches, ids, registered; } CpdState;      /* change: counts every attach and detach */
typedef struct { unsigned ids, ifnum, config, score, change; } CpdProbe;                                  /* what USBware asked us about. ifnum -1: the whole device. config: prescribed one, -1: none. change: CpdState.change at that time */
typedef struct { unsigned saved[5], linked[5], token[5]; } CpdKick;                                       /* usbmux OUT, IN, network IN, OUT: finished and not noticed; lost by the controller; its last word */
typedef struct { unsigned n, back; struct { unsigned in, len, rc, got, ms, toggle; } e[CPD_TRACED]; } CpdTrace;  /* toggle: before << 4 | after. back: how often it was put back */
#endif
