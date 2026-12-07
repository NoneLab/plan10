#ifndef P9_POSIXENV_H
#define P9_POSIXENV_H

/* Packed NUL-separated NAME=value strings, length excludes extra sentinel. */
#define P9_ENV_BYTES_MAX 65536U
#define P9_ENV_COUNT_MAX 4096U
#define P9_ENV_VALUE_MAX 16300U /* native #e device limit */

#endif
