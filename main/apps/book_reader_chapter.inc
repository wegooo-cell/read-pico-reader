/* Shared reader chapter lookup. / 双机共用正文位置的章节识别。 */
#include "../book/book_chapter_label.h"
#if defined(ESP_PLATFORM) && !KIIKO_BOARD_METALIO47 && defined(__GNUC__) && !defined(__clang__)
#pragma GCC push_options
#pragma GCC optimize("Os")
#endif
static uint32_t chapter_utf8_decode(const char *s, size_t len, size_t *step) {
    const unsigned char c0 = (unsigned char)s[0];
    if (c0 < 0x80) { *step = 1; return c0; }
    if ((c0 & 0xe0) == 0xc0 && len >= 2) {
        *step = 2;
        return ((uint32_t)(c0 & 0x1f) << 6) | (uint32_t)((unsigned char)s[1] & 0x3f);
    }
    if ((c0 & 0xf0) == 0xe0 && len >= 3) {
        *step = 3;
        return ((uint32_t)(c0 & 0x0f) << 12) | ((uint32_t)((unsigned char)s[1] & 0x3f) << 6) |
               (uint32_t)((unsigned char)s[2] & 0x3f);
    }
    if ((c0 & 0xf8) == 0xf0 && len >= 4) {
        *step = 4;
        return ((uint32_t)(c0 & 0x07) << 18) | ((uint32_t)((unsigned char)s[1] & 0x3f) << 12) |
               ((uint32_t)((unsigned char)s[2] & 0x3f) << 6) | (uint32_t)((unsigned char)s[3] & 0x3f);
    }
    *step = 1;
    return c0;
}

static size_t chapter_utf8_prev(const char *s, size_t end, uint32_t *cp_out) {
    if (!end) return 0;
    size_t start = end;
    do { --start; } while (start > 0 && (((unsigned char)s[start] & 0xc0) == 0x80));
    size_t step = 1;
    *cp_out = chapter_utf8_decode(s + start, end - start, &step);
    return (start + step == end) ? start : end - 1;
}

static bool chapter_cp_is_footnote_symbol(uint32_t cp) {
    return (cp >= 0x2460 && cp <= 0x249b) || /* ①..⑳ ⑴..⒇ ⒈..⒛ */
           cp == 0x24ea ||                   /* ⓪ */
           (cp >= 0x2776 && cp <= 0x2793) || /* ❶..➓ ⓫..⓳ */
           (cp >= 0x3251 && cp <= 0x325f) || /* ㉑..㉟ */
           (cp >= 0x32b1 && cp <= 0x32bf) || /* ㊱..㊿ */
           cp == 0x2070 || cp == 0x00b9 || cp == 0x00b2 || cp == 0x00b3 ||
           (cp >= 0x2074 && cp <= 0x2079) || /* ⁰¹²³⁴..⁹ */
           cp == '*' || cp == 0x2217 || cp == 0xff0a || cp == 0x2020 ||
           cp == 0x2021 || cp == 0x203b || cp == 0x00a7; /* * ∗ ＊ † ‡ ※ § */
}

static size_t chapter_trim_trailing_ws(const char *s, size_t len) {
    while (len > 0) {
        if (s[len - 1] == ' ' || s[len - 1] == '\t' || s[len - 1] == '\r' || s[len - 1] == '\n') {
            --len;
        } else if (len >= 2 && (unsigned char)s[len - 2] == 0xc2 && (unsigned char)s[len - 1] == 0xa0) {
            len -= 2;
        } else if (len >= 3 && (unsigned char)s[len - 3] == 0xe3 && (unsigned char)s[len - 2] == 0x80 &&
                   (unsigned char)s[len - 1] == 0x80) {
            len -= 3;
        } else {
            break;
        }
    }
    return len;
}

static uint32_t chapter_matching_note_open(uint32_t close_cp) {
    if (close_cp == ']') return '[';
    if (close_cp == 0xff3d) return 0xff3b; /* ［］ */
    if (close_cp == 0x3015) return 0x3014; /* 〔〕 */
    if (close_cp == 0x3011) return 0x3010; /* 【】 */
    return 0;
}

static bool chapter_inside_is_note_tag(const char *s, size_t len) {
    while (len && (*s == ' ' || *s == '\t')) { ++s; --len; }
    len = chapter_trim_trailing_ws(s, len);
    if (!len) return false;
    bool has_prefix = false;
    if (len >= 4 && (s[0] == 'n' || s[0] == 'N') && (s[1] == 'o' || s[1] == 'O') &&
        (s[2] == 't' || s[2] == 'T') && (s[3] == 'e' || s[3] == 'E')) {
        s += 4; len -= 4; has_prefix = true;
        while (len && (*s == ' ' || *s == '\t')) { ++s; --len; }
        if (!len) return true;
    }
    unsigned count = 0;
    bool has_digit_or_sym = has_prefix, single_alpha = false;
    for (size_t i = 0; i < len;) {
        size_t step = 1;
        const uint32_t cp = chapter_utf8_decode(s + i, len - i, &step);
        i += step;
        if (++count > 4) return false;
        if ((cp >= '0' && cp <= '9') || (cp >= 0xff10 && cp <= 0xff19)) has_digit_or_sym = true;
        else if (cp == 0x6ce8 || cp == 0x8a3b || cp == '*' || cp == 0x2217 || cp == 0xff0a ||
                 cp == 0x2020 || cp == 0x2021 || cp == 0x203b) has_digit_or_sym = true;
        else if (!has_prefix && ((cp >= 'a' && cp <= 'z') || (cp >= 'A' && cp <= 'Z'))) single_alpha = true;
        else return false;
    }
    if (single_alpha && count != 1) return false;
    return has_digit_or_sym || (single_alpha && count == 1);
}

static void chapter_strip_trailing_footnote(char *text) {
    if (!text) return;
    size_t len = strlen(text);
    while (len) {
        size_t trim = chapter_trim_trailing_ws(text, len);
        if (!trim) break;
        uint32_t last = 0;
        const size_t prev = chapter_utf8_prev(text, trim, &last);
        if (chapter_cp_is_footnote_symbol(last)) {
            if (!prev) break;
            len = prev;
            continue;
        }
        const uint32_t want_open = chapter_matching_note_open(last);
        if (want_open) {
            size_t scan = prev;
            bool found = false;
            for (unsigned back = 0; scan > 0 && back < 10; ++back) {
                uint32_t cp = 0;
                const size_t next = chapter_utf8_prev(text, scan, &cp);
                if (cp == want_open) {
                    if (next > 0 && chapter_inside_is_note_tag(text + scan, prev - scan)) {
                        len = next;
                        found = true;
                    }
                    break;
                }
                scan = next;
            }
            if (found) continue;
        }
        len = trim;
        break;
    }
    len = chapter_trim_trailing_ws(text, len);
    text[len] = 0;
}

static void reader_current_chapter(char *dst, size_t cap) {
    if (!cap) return;
    dst[0] = 0;
    const size_t offset = reader_page_offset(s_page);
    if (book_kind() == BOOK_KIND_TXT) {
        const size_t toc = book_navigation_position(s_chapter, offset);
        // A logical TXT chapter can span multiple physical file segments.
        if (toc != SIZE_MAX) (void)book_navigation_title(toc, dst, cap);
        return;
    }

    const bool selected = s_selected_toc < book_navigation_count() &&
        book_navigation_chapter(s_selected_toc) == s_chapter && offset >= s_selected_toc_offset;
    if (selected && book_navigation_title(s_selected_toc, dst, cap) != ESP_OK) dst[0] = 0;
    if (!dst[0] && book_chapter_title(s_chapter, dst, cap) != ESP_OK) dst[0] = 0;

    // EPUB may contain several verified body chapter headings in the same XHTML.
    size_t first_after = 0, end = s_block_count;
    while (first_after < end) {
        const size_t middle = first_after + (end - first_after) / 2;
        if (s_blocks[middle].offset <= offset) first_after = middle + 1;
        else end = middle;
    }
    while (first_after > 0) {
        const blk_t *block = &s_blocks[--first_after];
        if (selected && block->offset < s_selected_toc_offset) break;
        if (!block->chapter_start || !block->len) continue;
        size_t bytes = block->len;
        if (first_after + 1 < s_block_count && s_blocks[first_after + 1].heading_subtitle) {
            const blk_t *subtitle = &s_blocks[first_after + 1];
            bytes = subtitle->offset + subtitle->len - block->offset;
        }
        char current[193];
        size_t length = bytes < sizeof(current) ? bytes : sizeof(current) - 1;
        const char *heading = s_text + block->offset;
        while (length && ((unsigned char)heading[length] & 0xc0) == 0x80) --length;
        memcpy(current, heading, length);
        current[length] = 0;
        for (size_t i = 0; i < length; ++i)
            if (current[i] == '\r' || current[i] == '\n') current[i] = ' ';
        chapter_label_t original = chapter_label_parse(dst, true), actual = chapter_label_parse(current, true);
        // 目录含副题、正文只写章号时保留更完整的目录名称。
        // Keep the fuller TOC label when the body repeats only its number.
        if (!(chapter_label_same_number(original, actual) && *original.subtitle && !*actual.subtitle)) {
            length = strlen(current);
            if (length >= cap) length = cap - 1;
            while (length && ((unsigned char)current[length] & 0xc0) == 0x80) --length;
            memcpy(dst, current, length);
            dst[length] = 0;
        }
        break;
    }
    if (!strcmp(dst, "本章") || !strcmp(dst, "章节")) dst[0] = 0;
    else chapter_strip_trailing_footnote(dst);
}
#if defined(ESP_PLATFORM) && !KIIKO_BOARD_METALIO47 && defined(__GNUC__) && !defined(__clang__)
#pragma GCC pop_options
#endif
