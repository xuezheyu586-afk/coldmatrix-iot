#ifndef TIME_SYNC_H
#define TIME_SYNC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

void time_sync_init(void);
bool time_sync_wait(uint32_t timeout_ms);
bool time_sync_is_ready(void);
uint32_t time_sync_unix(void);
void time_sync_format(char *buf, size_t size);

#endif
