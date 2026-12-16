/*
 * log.h - console logging.  Under PSPLINK stdout goes to the pspsh console.
 */
#ifndef LOG_H
#define LOG_H

#include <stdio.h>

#define LOG(fmt, ...) \
    do { printf("[ledvis] " fmt "\n", ##__VA_ARGS__); fflush(stdout); } while (0)

#endif /* LOG_H */
