#ifndef GB2312_CONV_H
#define GB2312_CONV_H

#include <stdint.h>
#include <stddef.h>

/**
 * UTF-8 to GB2312 converter for ESP32
 * Converts UTF-8 encoded Chinese text to GB2312 for TJC serial screen display.
 */

/**
 * Convert a UTF-8 string to GB2312 encoding.
 * @param utf8     Input UTF-8 string (null-terminated)
 * @param gb2312   Output buffer for GB2312 bytes
 * @param gb_size  Size of output buffer
 * @return Number of GB2312 bytes written (excluding null terminator),
 *         or -1 if buffer too small. Output is null-terminated.
 */
int utf8_to_gb2312(const char *utf8, uint8_t *gb2312, size_t gb_size);

#endif
