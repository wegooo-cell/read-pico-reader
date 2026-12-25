#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 mindreset
# SPDX-License-Identifier: Apache-2.0
"""Host regression tests for streaming full-book search (TXT UTF-8/GBK + EPUB multi/windowed)."""
from pathlib import Path
import subprocess
import tempfile
import zipfile

ROOT = Path(__file__).resolve().parents[1]

HARNESS = r'''
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "book_source.h"
#include "book_search.h"
#include "ttf_font.h"

void ttf_font_close_embedded(void) {}
int ttf_font_open_mem(uint8_t *data, size_t len, const char *label) {
    (void)data; (void)len; (void)label; return 0;
}

static void verify_utf8_valid(const char *s) {
    const unsigned char *p = (const unsigned char *)s;
    while (*p) {
        if (*p < 0x80) { ++p; continue; }
        if ((*p & 0xe0) == 0xc0) { assert((p[1] & 0xc0) == 0x80); p += 2; continue; }
        if ((*p & 0xf0) == 0xe0) { assert((p[1] & 0xc0) == 0x80 && (p[2] & 0xc0) == 0x80); p += 3; continue; }
        if ((*p & 0xf8) == 0xf0) { assert((p[1] & 0xc0) == 0x80 && (p[2] & 0xc0) == 0x80 && (p[3] & 0xc0) == 0x80); p += 4; continue; }
        assert(0 && "invalid utf8 in snippet");
    }
}

static void run_to_done(book_search_t *s) {
    int guard = 0;
    while (book_search_step(s, 1000)) {
        assert(++guard < 20000);
    }
    assert(!book_search_active(s));
}

int main(int argc, char **argv) {
    assert(argc == 5);
    const char *txt_utf8 = argv[1];
    const char *txt_gbk = argv[2];
    const char *epub_multi = argv[3];
    const char *epub_windowed = argv[4];

    book_search_t s;
    book_search_init(&s);

    /* 1. Multi-chapter UTF-8 TXT: title + body hits, no duplicate heading, preserve active map, exact jump */
    assert(book_open(txt_utf8) == ESP_OK);
    html_text_t active = {0};
    assert(book_chapter_load_blocks(0, &active) == ESP_OK);
    size_t nav_before = book_navigation_position(0, active.len > 10 ? 10 : 0);
    assert(book_search_start(&s, "   ") == ESP_ERR_INVALID_ARG);
    assert(book_search_start(&s, "文联大院") == ESP_OK);
    run_to_done(&s);
    assert(book_search_count(&s) >= 2);
    /* Active TXT chapter navigation map must remain intact after full-book search */
    assert(book_navigation_position(0, active.len > 10 ? 10 : 0) == nav_before);
    html_text_free(&active);

    bool saw_title = false, saw_body = false;
    for (size_t i = 0; i < book_search_count(&s); ++i) {
        const book_search_hit_t *h = book_search_hit(&s, i);
        assert(h);
        verify_utf8_valid(h->title);
        verify_utf8_valid(h->snippet);
        assert(h->match_len == strlen("文联大院"));
        assert(h->match_start + h->match_len <= strlen(h->snippet));
        assert(!memcmp(h->snippet + h->match_start, "文联大院", h->match_len));
        if (h->chapter_occ == 0) {
            saw_title = true;
            assert(strstr(h->snippet, "【章题】") != NULL);
            assert(strstr(h->title, "第四章") != NULL);
        } else {
            saw_body = true;
            assert(strstr(h->title, "第四章") != NULL);
            assert(h->source_offset == UINT32_MAX);
            html_text_t landed = {0};
            size_t local = 0;
            assert(book_chapter_load_part(h->chapter, h->offset, false, NULL, SIZE_MAX, &local, &landed) == ESP_OK);
            assert(local + strlen("文联大院") <= landed.len);
            assert(!memcmp(landed.utf8 + local, "文联大院", strlen("文联大院")));
            html_text_free(&landed);
        }
    }
    assert(saw_title && saw_body);

    /* Case-insensitive ASCII search */
    assert(book_search_start(&s, "kIiKoReAd") == ESP_OK);
    run_to_done(&s);
    assert(book_search_count(&s) == 2);
    assert(book_search_hit(&s, 0)->match_len == strlen("kiikoread"));
    book_search_reset(&s);
    book_close();

    /* 2. GBK TXT search + exact UTF-8 offset jump */
    assert(book_open(txt_gbk) == ESP_OK);
    assert(book_search_start(&s, "庄之蝶") == ESP_OK);
    run_to_done(&s);
    assert(book_search_count(&s) == 2);
    for (size_t i = 0; i < book_search_count(&s); ++i) {
        const book_search_hit_t *h = book_search_hit(&s, i);
        verify_utf8_valid(h->snippet);
        html_text_t landed = {0};
        size_t local = 0;
        assert(book_chapter_load_part(h->chapter, h->offset, false, NULL, SIZE_MAX, &local, &landed) == ESP_OK);
        assert(!memcmp(landed.utf8 + local, "庄之蝶", strlen("庄之蝶")));
        html_text_free(&landed);
    }
    book_search_reset(&s);
    book_close();

    /* 3. Multi-chapter EPUB: skips head/style/script/comment/comic image, decodes entities & inline spans, doesn't glue blocks */
    assert(book_open(epub_multi) == ESP_OK);
    assert(book_search_start(&s, "庄之蝶") == ESP_OK);
    run_to_done(&s);
    /* Should match: ch1 inline span, ch1 entity &#x5e84;之蝶, ch2 body; NOT head/style/script/comment/split-block */
    assert(book_search_count(&s) == 3);
    for (size_t i = 0; i < book_search_count(&s); ++i) {
        const book_search_hit_t *h = book_search_hit(&s, i);
        verify_utf8_valid(h->title);
        verify_utf8_valid(h->snippet);
        assert(h->source_offset != UINT32_MAX);
        html_text_t landed = {0};
        size_t local = 0;
        assert(book_chapter_load_part(h->chapter, 0, false, NULL, h->source_offset, &local, &landed) == ESP_OK);
        assert(landed.target_found);
        assert(local + strlen("庄之蝶") <= landed.len);
        assert(!memcmp(landed.utf8 + local, "庄之蝶", strlen("庄之蝶")));
        html_text_free(&landed);
    }
    assert(strstr(book_search_hit(&s, 2)->title, "第二章") != NULL);

    /* Ensure block boundary doesn't glue 庄</p><p>之蝶 */
    assert(book_search_start(&s, "跨段词组") == ESP_OK);
    run_to_done(&s);
    assert(book_search_count(&s) == 0);
    book_search_reset(&s);
    book_close();

    /* 4. Large single-chapter windowed EPUB (>140 KiB): streaming boundary hits, active parts untouched,
          exact mid-text jump + lossless close/reopen tagged byte_off, and early stop + 100-hit cap */
    assert(book_open(epub_windowed) == ESP_OK);
    html_text_t win_active = {0};
    size_t win_local = 0;
    assert(book_chapter_load_part(0, 0, false, NULL, SIZE_MAX, &win_local, &win_active) == ESP_OK);
    assert(win_active.part_more);
    size_t saved_first_len = win_active.len;
    html_text_free(&win_active);

    /* Search for unique markers placed across chunk boundaries (4KiB / 8KiB / >128KiB) */
    assert(book_search_start(&s, "边界锚点标记") == ESP_OK);
    run_to_done(&s);
    assert(book_search_count(&s) == 4);
    assert(book_search_hit(&s, 3)->percent >= 70);
    assert(strstr(book_search_hit(&s, 3)->title, "后段章节") != NULL);

    /* Verify active windowed part stream was NOT disturbed by search: advance from window 0 -> window 1 */
    html_text_t win_next = {0};
    assert(book_chapter_load_part(0, saved_first_len + 1, false, NULL, SIZE_MAX, &win_local, &win_next) == ESP_OK);
    assert(win_next.part_base == saved_first_len + 1);
    html_text_free(&win_next);

    /* Jump directly to the late hit (~80% into 400KB chapter) via source_offset and verify exact text + reopen! */
    const book_search_hit_t *late = book_search_hit(&s, 3);
    html_text_t jumped = {0};
    size_t j_local = 0;
    assert(book_chapter_load_part(late->chapter, 0, false, NULL, late->source_offset, &j_local, &jumped) == ESP_OK);
    assert(jumped.target_found);
    assert(jumped.part_base & ((size_t)1u << 31));
    assert(j_local + strlen("边界锚点标记") <= jumped.len);
    assert(!memcmp(jumped.utf8 + j_local, "边界锚点标记", strlen("边界锚点标记")));
    size_t saved_byte_off = jumped.part_base + j_local;
    char expected_prefix[32];
    memcpy(expected_prefix, jumped.utf8 + j_local, sizeof(expected_prefix) - 1);
    expected_prefix[sizeof(expected_prefix) - 1] = 0;
    html_text_free(&jumped);

    /* Close and reopen book at saved_byte_off: must land at the exact same searched sentence! */
    book_search_reset(&s);
    book_close();
    assert(book_open(epub_windowed) == ESP_OK);
    html_text_t reopened = {0};
    size_t r_local = 0;
    assert(book_chapter_load_part(0, saved_byte_off, false, NULL, SIZE_MAX, &r_local, &reopened) == ESP_OK);
    assert(reopened.part_base + r_local == saved_byte_off);
    assert(!memcmp(reopened.utf8 + r_local, expected_prefix, strlen(expected_prefix)));
    html_text_free(&reopened);

    /* Test BOOK_SEARCH_MAX_RESULTS cap (100) + early stop */
    assert(book_search_start(&s, "重复样本") == ESP_OK);
    run_to_done(&s);
    assert(book_search_count(&s) == BOOK_SEARCH_MAX_RESULTS);
    assert(s.truncated);

    assert(book_search_start(&s, "边界锚点标记") == ESP_OK);
    assert(book_search_step(&s, 1));
    book_search_stop(&s);
    assert(!book_search_active(&s));
    assert(s.stopped);
    assert(book_search_count(&s) >= 1 && book_search_count(&s) < 4);

    book_search_reset(&s);
    book_close();
    printf("book_search: TXT UTF-8/GBK, EPUB multi/windowed, boundary streaming, exact jump & cap passed\n");
    return 0;
}
'''


def make_fixtures(work: Path):
    txt_utf8 = work / "novel_utf8.txt"
    txt_utf8.write_text(
        "第一章 初入西京\n"
        "城墙根下风起微凉，KiikoRead 正在测试大小写检索。\n\n"
        "第二章 旧书摊\n"
        "摊主说这本古籍里提到过 kiikoread 的故事。\n\n"
        "第三章 秋雨\n"
        "细雨绵绵落了整夜。\n\n"
        "第四章 文联大院风波\n"
        "柳月就去了文联大院这边，见院里热闹非凡。\n",
        encoding="utf-8",
    )

    txt_gbk = work / "novel_gbk.txt"
    txt_gbk.write_bytes((
        "第一章 序幕\r\n"
        "西京城里人人皆知庄之蝶的名字。\r\n"
        "第二章 风波\r\n"
        "午后庄之蝶在书房提笔写字。\r\n"
    ).encode("gbk"))

    epub_multi = work / "multi.epub"
    jpg_stub = b'\xff\xd8\xff\xc0\x00\x0b\x08\x00\x50\x00\x40\x01\x01\x11\x00\xff\xd9'
    with zipfile.ZipFile(epub_multi, "w", compression=zipfile.ZIP_DEFLATED) as zf:
        zf.writestr("mimetype", "application/epub+zip")
        zf.writestr("META-INF/container.xml",
                    '<container><rootfiles><rootfile full-path="OEBPS/book.opf" '
                    'media-type="application/oebps-package+xml"/></rootfiles></container>')
        zf.writestr("OEBPS/book.opf",
                    '<package><manifest>'
                    '<item id="toc" href="toc.ncx" media-type="application/x-dtbncx+xml"/>'
                    '<item id="c1" href="ch1.xhtml" media-type="application/xhtml+xml"/>'
                    '<item id="img1" href="comic.jpg" media-type="image/jpeg"/>'
                    '<item id="c2" href="ch2.xhtml" media-type="application/xhtml+xml"/>'
                    '</manifest><spine toc="toc">'
                    '<itemref idref="c1"/><itemref idref="img1"/><itemref idref="c2"/>'
                    '</spine></package>')
        zf.writestr("OEBPS/toc.ncx",
                    '<ncx><navMap>'
                    '<navPoint><navLabel><text>第一章 开篇</text></navLabel><content src="ch1.xhtml"/></navPoint>'
                    '<navPoint><navLabel><text>第二章 重逢</text></navLabel><content src="ch2.xhtml"/></navPoint>'
                    '</navMap></ncx>')
        zf.writestr("OEBPS/ch1.xhtml",
                    '<html><head><title>庄之蝶元数据</title>'
                    '<style>/* 庄之蝶 */ .a { color: black; }</style>'
                    '<script>var x = "庄之蝶"; if (a < b) {}</script></head>'
                    '<body><!-- 庄之蝶注释 -->'
                    '<p>行内标签测试：<span>庄</span>之蝶在此出现。</p>'
                    '<p>实体测试：&#x5e84;之蝶与&amp;朋友。</p>'
                    '<p>跨段</p><p>词组不应粘连。</p>'
                    '</body></html>')
        zf.writestr("OEBPS/comic.jpg", jpg_stub)
        zf.writestr("OEBPS/ch2.xhtml",
                    '<html><body><h1>第二章 重逢</h1>'
                    '<p>黄昏时分，庄之蝶走出南门。</p></body></html>')

    epub_windowed = work / "windowed.epub"
    # Build >220 KiB single-chapter XHTML with anchors and 4 boundary markers
    filler = "<p>重复样本：西京城中长街曲巷烟火气十足，石榴花开满庭院，书声琅琅。</p>\n"
    parts = [
        '<html><head><title>长篇单章</title></head><body>',
        '<h2 id="s1">前段章节</h2>',
        filler * 40,
        '<p>第一处边界锚点标记出现在前段。</p>\n',
        filler * 85,  # pushes past 8 KiB rolling buffer boundary
        '<p>第二处边界锚点标记跨过缓冲边界。</p>\n',
        filler * 700, # pushes well past 64 KiB
        '<p>第三处边界锚点标记在中后段。</p>\n',
        '<h2 id="s2">后段章节</h2>',
        filler * 1500, # pushes past 180 KiB
        '<p>第四处边界锚点标记位于深层分段窗口，验证精准跳转与重启保进度。</p>\n',
        filler * 200,
        '</body></html>',
    ]
    body_html = "".join(parts)
    with zipfile.ZipFile(epub_windowed, "w", compression=zipfile.ZIP_DEFLATED) as zf:
        zf.writestr("mimetype", "application/epub+zip")
        zf.writestr("META-INF/container.xml",
                    '<container><rootfiles><rootfile full-path="OEBPS/book.opf" '
                    'media-type="application/oebps-package+xml"/></rootfiles></container>')
        zf.writestr("OEBPS/book.opf",
                    '<package><manifest>'
                    '<item id="toc" href="toc.ncx" media-type="application/x-dtbncx+xml"/>'
                    '<item id="long" href="long.xhtml" media-type="application/xhtml+xml"/>'
                    '</manifest><spine toc="toc"><itemref idref="long"/></spine></package>')
        zf.writestr("OEBPS/toc.ncx",
                    '<ncx><navMap>'
                    '<navPoint><navLabel><text>前段章节</text></navLabel><content src="long.xhtml#s1"/></navPoint>'
                    '<navPoint><navLabel><text>后段章节</text></navLabel><content src="long.xhtml#s2"/></navPoint>'
                    '</navMap></ncx>')
        zf.writestr("OEBPS/long.xhtml", body_html)

    return txt_utf8, txt_gbk, epub_multi, epub_windowed


def main():
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        harness = work / "test_search.c"
        harness.write_text(HARNESS, encoding="utf-8")
        exe = work / "test_search"
        sources = [
            harness,
            ROOT / "main/book/book_source.c",
            ROOT / "main/book/book_search.c",
            ROOT / "main/book/book_epub.c",
            ROOT / "main/book/book_txt.c",
            ROOT / "main/book/book_fb2.c",
            ROOT / "main/book/book_mobi.c",
            ROOT / "main/book/book_index_cache.c",
            ROOT / "main/book/book_image_header.c",
            ROOT / "main/book/zip_reader.c",
            ROOT / "main/book/html_text.c",
            ROOT / "main/book/gbk.c",
        ]
        subprocess.run([
            "cc", "-std=c11", "-D_POSIX_C_SOURCE=200809L", "-Wall", "-Wextra", "-Werror",
            "-g", "-fsanitize=address,undefined",
            "-I" + str(ROOT / "tools/book_epub_stubs"),
            "-I" + str(ROOT / "tools/zip_host_stubs"),
            "-I" + str(ROOT / "main/book"),
            *[str(s) for s in sources],
            "-lz", "-o", str(exe),
        ], check=True)
        fixtures = make_fixtures(work)
        subprocess.run([str(exe), *[str(p) for p in fixtures]], check=True)


if __name__ == "__main__":
    main()
