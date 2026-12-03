/**
 * UTF-8 to GB2312 converter implementation
 * 
 * Converts UTF-8 encoded text (from DeepSeek API) to GB2312 encoding
 * required by the TJC serial screen connected to STM32.
 *
 * To generate a full Unicode→GB2312 mapping table, run:
 *   python3 generate_gb2312_table.py > gb2312_full_table.h
 * Then replace the placeholder lookup with the full table.
 */

#include "gb2312_conv.h"
#include <string.h>

/* ---- Unicode BMP → GB2312 mapping entry ---- */
typedef struct {
    uint16_t unicode;   /* Unicode code point (BMP only) */
    uint16_t gb;        /* GB2312 encoding: high byte | (low byte << 8) */
} ucs2gb_t;

/* Forward declaration of lookup table (defined below) */
static int gb2312_lookup(uint16_t ucs, uint8_t *gb_hi, uint8_t *gb_lo);

/* ---- UTF-8 decode helpers ---- */

/* Returns byte length of UTF-8 sequence given first byte, or 0 if invalid */
static inline uint8_t utf8_seq_len(uint8_t first_byte)
{
    if ((first_byte & 0x80) == 0x00) return 1;  /* ASCII */
    if ((first_byte & 0xE0) == 0xC0) return 2;  /* 2-byte */
    if ((first_byte & 0xF0) == 0xE0) return 3;  /* 3-byte (most Chinese) */
    if ((first_byte & 0xF8) == 0xF0) return 4;  /* 4-byte (supplementary) */
    return 0;  /* invalid */
}

/* Decode a UTF-8 sequence into a Unicode code point.
 * Returns number of bytes consumed, or 0 on error. */
static uint8_t utf8_decode(const uint8_t *s, uint32_t *cp)
{
    uint8_t len = utf8_seq_len(s[0]);
    if (len == 0) return 0;

    switch (len) {
    case 1:
        *cp = s[0];
        return 1;
    case 2:
        if ((s[1] & 0xC0) != 0x80) return 0;
        *cp = ((uint32_t)(s[0] & 0x1F) << 6) | (s[1] & 0x3F);
        return (*cp >= 0x80) ? 2 : 0;
    case 3:
        if ((s[1] & 0xC0) != 0x80 || (s[2] & 0xC0) != 0x80) return 0;
        *cp = ((uint32_t)(s[0] & 0x0F) << 12)
            | ((uint32_t)(s[1] & 0x3F) << 6)
            | (s[2] & 0x3F);
        return (*cp >= 0x800) ? 3 : 0;
    case 4:
        if ((s[1] & 0xC0) != 0x80 || (s[2] & 0xC0) != 0x80
            || (s[3] & 0xC0) != 0x80) return 0;
        *cp = ((uint32_t)(s[0] & 0x07) << 18)
            | ((uint32_t)(s[1] & 0x3F) << 12)
            | ((uint32_t)(s[2] & 0x3F) << 6)
            | (s[3] & 0x3F);
        return (*cp >= 0x10000) ? 4 : 0;
    default:
        return 0;
    }
}

/* ---- Main conversion ---- */
int utf8_to_gb2312(const char *utf8, uint8_t *gb2312, size_t gb_size)
{
    const uint8_t *src = (const uint8_t *)utf8;
    uint8_t *dst = gb2312;
    const uint8_t *dst_end = gb2312 + gb_size - 1;  /* reserve 1 for null */

    if (!utf8 || !gb2312 || gb_size == 0) return -1;

    while (*src && dst < dst_end) {
        /* TJC xstr does NOT need \r\n — keep only \n as line break.
         * \r (0x0D) in xstr text payload may be interpreted as control
         * char by TJC firmware, causing garbled or blank display. */
        if (*src == '\r') {
            src++;
            continue;
        }
        if (*src == '\n') {
            *dst++ = '\n';
            src++;
            continue;
        }

        uint32_t ucs;
        uint8_t seq_len = utf8_decode(src, &ucs);

        if (seq_len == 0) {
            /* Invalid UTF-8, skip this byte */
            src++;
            continue;
        }

        if (ucs < 0x80) {
            /* ASCII: direct pass-through */
            *dst++ = (uint8_t)ucs;
        } else {
            /* Try GB2312 lookup */
            uint8_t gb_hi, gb_lo;
            if (gb2312_lookup((uint16_t)ucs, &gb_hi, &gb_lo)) {
                if (dst + 1 < dst_end) {
                    *dst++ = gb_hi;
                    *dst++ = gb_lo;
                } else {
                    break;
                }
            } else {
                /* Unknown character → output '?' */
                *dst++ = '?';
            }
        }
        src += seq_len;
    }

    *dst = '\0';
    return (int)(dst - gb2312);
}

/* ================================================================
 * Unicode → GB2312 Lookup Table
 * 
 * Sorted by Unicode code point for binary search.
 * Only includes the most common Chinese characters + symbols.
 * 
 * To regenerate the full table (~7445 entries), use:
 *   pip install unihan-etl
 *   python3 -c "
 *   import json, struct
 *   # Load Unihan data and GB2312 mapping
 *   # Generate sorted (unicode, gb2312) pairs
 *   "
 * ================================================================ */

/* GB2312 common symbols and punctuation */
static const ucs2gb_t symbol_table[] = {
    {0x00A0, 0xA1A1}, /* NBSP → GB2312 space */
    {0x00A7, 0xA1E9}, /* § */
    {0x00B0, 0xA1E3}, /* ° */
    {0x00B1, 0xA1E4}, /* ± */
    {0x00D7, 0xA1E5}, /* × */
    {0x00F7, 0xA1E6}, /* ÷ */
    {0x2014, 0xA1AA}, /* — (em dash) */
    {0x2016, 0xA1AC}, /* ‖ */
    {0x2018, 0xA1AE}, /* ' */
    {0x2019, 0xA1AF}, /* ' */
    {0x201C, 0xA1B0}, /* " */
    {0x201D, 0xA1B1}, /* " */
    {0x2026, 0xA1AD}, /* … */
    {0x2103, 0xA1E6}, /* ℃ → mapped to °C symbol area */
    {0x223C, 0xA1E7}, /* ～ */
    {0x2500, 0xA1AA}, /* ─ (box drawing) */
    {0x3000, 0xA1A1}, /* Ideographic space */
    {0x3001, 0xA1A2}, /* 、 */
    {0x3002, 0xA1A3}, /* 。 */
    {0x300A, 0xA1B6}, /* 《 */
    {0x300B, 0xA1B7}, /* 》 */
    {0x300E, 0xA1BA}, /* 『 */
    {0x300F, 0xA1BB}, /* 』 */
    {0x3010, 0xA1BE}, /* 【 */
    {0x3011, 0xA1BF}, /* 】 */
    {0x3014, 0xA1BC}, /* 〔 */
    {0x3015, 0xA1BD}, /* 〕 */
    {0xFF01, 0xA3A1}, /* ！ */
    {0xFF02, 0xA3A2}, /* ＂ (fullwidth) */
    {0xFF03, 0xA3A3}, /* ＃ */
    {0xFF04, 0xA1E8}, /* ￥ (yuan sign mapping) */
    {0xFF05, 0xA3A5}, /* ％ */
    {0xFF06, 0xA3A6}, /* ＆ */
    {0xFF07, 0xA3A7}, /* ＇ */
    {0xFF08, 0xA3A8}, /* （ */
    {0xFF09, 0xA3A9}, /* ） */
    {0xFF0A, 0xA3AA}, /* ＊ */
    {0xFF0B, 0xA3AB}, /* ＋ */
    {0xFF0C, 0xA3AC}, /* ， */
    {0xFF0D, 0xA3AD}, /* － */
    {0xFF0E, 0xA3AE}, /* ． */
    {0xFF0F, 0xA3AF}, /* ／ */
    {0xFF10, 0xA3B0}, /* ０ */
    {0xFF11, 0xA3B1}, /* １ */
    {0xFF12, 0xA3B2}, /* ２ */
    {0xFF13, 0xA3B3}, /* ３ */
    {0xFF14, 0xA3B4}, /* ４ */
    {0xFF15, 0xA3B5}, /* ５ */
    {0xFF16, 0xA3B6}, /* ６ */
    {0xFF17, 0xA3B7}, /* ７ */
    {0xFF18, 0xA3B8}, /* ８ */
    {0xFF19, 0xA3B9}, /* ９ */
    {0xFF1A, 0xA3BA}, /* ： */
    {0xFF1B, 0xA3BB}, /* ； */
    {0xFF1C, 0xA3BC}, /* ＜ */
    {0xFF1D, 0xA3BD}, /* ＝ */
    {0xFF1E, 0xA3BE}, /* ＞ */
    {0xFF1F, 0xA3BF}, /* ？ */
    {0xFF20, 0xA3C0}, /* ＠ */
    {0xFF21, 0xA3C1}, /* Ａ */
    {0xFF22, 0xA3C2}, /* Ｂ */
    {0xFF23, 0xA3C3}, /* Ｃ */
    {0xFF24, 0xA3C4}, /* Ｄ */
    {0xFF25, 0xA3C5}, /* Ｅ */
    {0xFF26, 0xA3C6}, /* Ｆ */
    {0xFF27, 0xA3C7}, /* Ｇ */
    {0xFF28, 0xA3C8}, /* Ｈ */
    {0xFF29, 0xA3C9}, /* Ｉ */
    {0xFF2A, 0xA3CA}, /* Ｊ */
    {0xFF2B, 0xA3CB}, /* Ｋ */
    {0xFF2C, 0xA3CC}, /* Ｌ */
    {0xFF2D, 0xA3CD}, /* Ｍ */
    {0xFF2E, 0xA3CE}, /* Ｎ */
    {0xFF2F, 0xA3CF}, /* Ｏ */
    {0xFF30, 0xA3D0}, /* Ｐ */
    {0xFF31, 0xA3D1}, /* Ｑ */
    {0xFF32, 0xA3D2}, /* Ｒ */
    {0xFF33, 0xA3D3}, /* Ｓ */
    {0xFF34, 0xA3D4}, /* Ｔ */
    {0xFF35, 0xA3D5}, /* Ｕ */
    {0xFF36, 0xA3D6}, /* Ｖ */
    {0xFF37, 0xA3D7}, /* Ｗ */
    {0xFF38, 0xA3D8}, /* Ｘ */
    {0xFF39, 0xA3D9}, /* Ｙ */
    {0xFF3A, 0xA3DA}, /* Ｚ */
    {0xFF3B, 0xA3DB}, /* ［ */
    {0xFF3C, 0xA3DC}, /* ＼ */
    {0xFF3D, 0xA3DD}, /* ］ */
    {0xFF3E, 0xA3DE}, /* ＾ */
    {0xFF3F, 0xA3DF}, /* ＿ */
    {0xFF40, 0xA3E0}, /* ｀ */
    {0xFF41, 0xA3E1}, /* ａ */
    {0xFF42, 0xA3E2}, /* ｂ */
    {0xFF43, 0xA3E3}, /* ｃ */
    {0xFF44, 0xA3E4}, /* ｄ */
    {0xFF45, 0xA3E5}, /* ｅ */
    {0xFF46, 0xA3E6}, /* ｆ */
    {0xFF47, 0xA3E7}, /* ｇ */
    {0xFF48, 0xA3E8}, /* ｈ */
    {0xFF49, 0xA3E9}, /* ｉ */
    {0xFF4A, 0xA3EA}, /* ｊ */
    {0xFF4B, 0xA3EB}, /* ｋ */
    {0xFF4C, 0xA3EC}, /* ｌ */
    {0xFF4D, 0xA3ED}, /* ｍ */
    {0xFF4E, 0xA3EE}, /* ｎ */
    {0xFF4F, 0xA3EF}, /* ｏ */
    {0xFF50, 0xA3F0}, /* ｐ */
    {0xFF51, 0xA3F1}, /* ｑ */
    {0xFF52, 0xA3F2}, /* ｒ */
    {0xFF53, 0xA3F3}, /* ｓ */
    {0xFF54, 0xA3F4}, /* ｔ */
    {0xFF55, 0xA3F5}, /* ｕ */
    {0xFF56, 0xA3F6}, /* ｖ */
    {0xFF57, 0xA3F7}, /* ｗ */
    {0xFF58, 0xA3F8}, /* ｘ */
    {0xFF59, 0xA3F9}, /* ｙ */
    {0xFF5A, 0xA3FA}, /* ｚ */
};

/* Full GB2312 table (7310 entries, auto-generated by generate_gb2312_table.py) */
#include "gb2312_full_table.h"

/* Number of entries in each table */
#define SYMBOL_COUNT  (sizeof(symbol_table) / sizeof(symbol_table[0]))
#define CJK_COUNT     (sizeof(cjk_common_table) / sizeof(cjk_common_table[0]))

/* Linear search in ucs2gb table (table need not be sorted) */
static int table_lookup(const ucs2gb_t *table, size_t count, uint16_t ucs,
                         uint8_t *gb_hi, uint8_t *gb_lo)
{
    for (size_t i = 0; i < count; i++) {
        if (table[i].unicode == ucs) {
            *gb_hi = (uint8_t)(table[i].gb >> 8);
            *gb_lo = (uint8_t)(table[i].gb & 0xFF);
            return 1;
        }
    }
    return 0;
}

/* Main lookup: tries CJK table first (larger), then symbol table */
static int gb2312_lookup(uint16_t ucs, uint8_t *gb_hi, uint8_t *gb_lo)
{
    /* For the fullwidth range (FF01-FF5E), map to ASCII-equivalent GB2312 */
    if (ucs >= 0xFF01 && ucs <= 0xFF5E) {
        /* Fullwidth to halfwidth ASCII: FF01→21, FF5E→7E */
        uint8_t ascii = (uint8_t)(ucs - 0xFF01 + 0x21);
        *gb_hi = 0xA3;
        *gb_lo = 0xA1 + (ascii - 0x21);
        return 1;
    }

    /* CJK Unified Ideographs: U+4E00-U+9FFF */
    if (ucs >= 0x4E00 && ucs <= 0x9FFF) {
        if (table_lookup(cjk_common_table, CJK_COUNT, ucs, gb_hi, gb_lo)) {
            return 1;
        }
    }

    /* Try symbol table */
    if (table_lookup(symbol_table, SYMBOL_COUNT, ucs, gb_hi, gb_lo)) {
        return 1;
    }

    /* Also handle Gen. Punctuation, CJK Symbols etc. via symbol table */
    return 0;
}
