#ifndef THYMEWM_LOG_H
#define THYMEWM_LOG_H

#include <stdio.h>

#define THYME_LOG_INFO(fmt, ...) fprintf(stderr, "thymewm: " fmt "\n", ##__VA_ARGS__)
#define THYME_LOG_WARN(fmt, ...) fprintf(stderr, "thymewm: warning: " fmt "\n", ##__VA_ARGS__)
#define THYME_LOG_ERR(fmt, ...)  fprintf(stderr, "thymewm: error: " fmt "\n", ##__VA_ARGS__)

#endif /* THYMEWM_LOG_H */
