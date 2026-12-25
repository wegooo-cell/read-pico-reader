/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 *
 * 中文：单遍提取章节文字，折叠空白并保留非空块和标题标记。
 * English: Extract chapter text in one pass, collapsing whitespace and preserving nonempty blocks and headings.
 *
 * 冻结：不执行脚本、不加载资源；输出有界，失败释放全部临时分配。
 * Frozen: Never execute scripts or load resources; bound output and release temporary allocations on failure.
 */
#include "html_text.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "esp_heap_caps.h"

#define PSRAM_CAPS (MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)
#define HTML_IMAGE_MAX 256u
#define HTML_IMAGE_PATH_MAX 511u
#define CSS_RULE_MAX 64u
#define CSS_ANCESTOR_MAX 64u

enum {
    CSS_ALIGN = 1u << 0,
    CSS_INDENT = 1u << 1,
    CSS_BEFORE = 1u << 2,
    CSS_AFTER = 1u << 3,
    CSS_FAMILY = 1u << 4,
    CSS_SIZE = 1u << 5,
    CSS_WEIGHT = 1u << 6,
    CSS_BREAK_BEFORE = 1u << 7,
    CSS_BREAK_AFTER = 1u << 8,
    CSS_AUTHORED = 1u << 9,
    CSS_HEADING_LAYOUT = 1u << 10,
    CSS_LOCAL_ALIGN = 1u << 11,
};

typedef struct {
    uint16_t mask;
    uint8_t align, indent, before, after, family, size, weight, page_break;
} css_style_t;

typedef struct {
    const char *selector;
    size_t length;
    unsigned specificity;
    css_style_t style;
} css_rule_t;

typedef struct {
    char tag[16];
    const char *attrs, *end;
} css_node_t;

#define HTML_NOTE_ID_CAP 64u
#define HTML_NOTE_REF_MAX 128u
#define HTML_NOTE_ID_MAX 512u
#define HTML_NOTE_TEXT_MAX 8192u

typedef struct {
    char id[HTML_NOTE_ID_CAP];
    size_t marker;
    size_t marker_len;
    int image;
    int ext;
} html_note_ref_t;

typedef struct {
    char id[HTML_NOTE_ID_CAP];
    size_t start;
    size_t end;
    size_t depth;
} html_note_id_t;

typedef struct {
    html_text_t text;
    size_t text_cap, block_cap, start;
    bool active, heading, block_heading, space;
    bool block_linked, block_auxiliary;
    uint8_t heading_level, block_heading_level;
    size_t depth, link_depth, auxiliary_depth;
    css_style_t current_style, block_style;
    // 规则表是解析器里最大的一块（64 × 24B）。留在栈上的话，任何从解析回调里往下走的
    // 长操作（解压、建表）都顶着它，主任务栈会不够用；放 PSRAM。
    // The rule table is the parser's largest object (64 × 24B). Keeping it on the stack means
    // any long call made from a parse callback -- inflate, table setup -- sits on top of it and
    // overruns the main stack, so it lives in PSRAM.
    css_rule_t* rules;
    size_t rule_count;
    css_node_t *ancestors;
    bool scoped_rules;
    const html_font_map_t* fonts;
    // run 表：块内字体一变就切一段，绘制时按段换字体，行宽算法不受影响。
    // run 表存在 text 里，成功时随输出一起交出去，失败时随 free 一起回收。
    // Run table: a new span starts wherever the face changes, so drawing can switch faces
    // without touching the line-width math. It lives in `text` so it is handed over on
    // success and reclaimed by the same free on failure.
    size_t run_cap, run_start, block_run_first;
    uint8_t family, run_slot;
    // 内联标签也会换字体，按开标签深度逐层记下当前槽，闭标签回退上一层。
    // Inline tags switch faces too: record the slot per open depth and fall back on close.
    uint8_t family_at[CSS_ANCESTOR_MAX];
    // 0 表示未设置，其余值为 align + 1。/ Zero means unset, otherwise align + 1.
    uint8_t align_at[CSS_ANCESTOR_MAX + 1];
    bool family_rules;
    // 脚注：正文 <a href="#id"> 注号 + 同章带 id 的注释文本；跨文件注号由 ext_notes 预先给出文本。
    // 表按需分配在 PSRAM，无脚注的章节零开销，避免小固定数组丢掉第 13 条注或前 16 个 id 后的锚点。
    // Footnotes: body <a href="#id"> markers plus same-chapter id elements; cross-file markers get
    // their text from ext_notes. Tables grow lazily in PSRAM so chapters without notes pay nothing.
    html_note_ref_t *note_refs;
    size_t note_ref_count, note_ref_cap;
    html_note_id_t *note_ids;
    size_t note_id_count, note_id_cap;
    bool note_open;
    size_t note_depth;
    size_t note_marker;
    int note_image;
    char note_target[HTML_NOTE_ID_CAP];
    int note_ext;
    const html_ext_note_t* ext_notes;
    size_t ext_note_count;
} writer_t;

static unsigned char lower(unsigned char c) {
    return c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c;
}

static bool ascii_space(unsigned char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f';
}

static bool name_char(unsigned char c) {
    c = lower(c);
    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == ':' || c == '-' || c == '_';
}

static bool name_equal(const char* name, const char* expected) {
    return strcmp(name, expected) == 0;
}

static const char* bounded_case_find(const char* at, const char* end, const char* needle) {
    size_t n = strlen(needle);
    if (!n || (size_t)(end - at) < n) return NULL;
    for (; at + n <= end; ++at) if (!strncasecmp(at, needle, n)) return at;
    return NULL;
}

static void css_apply(css_style_t* dst, const css_style_t* src) {
    if (src->mask & CSS_ALIGN) dst->align = src->align;
    if (src->mask & CSS_INDENT) dst->indent = src->indent;
    if (src->mask & CSS_BEFORE) dst->before = src->before;
    if (src->mask & CSS_AFTER) dst->after = src->after;
    if (src->mask & CSS_FAMILY) dst->family = src->family;
    if (src->mask & CSS_SIZE) dst->size = src->size;
    if (src->mask & CSS_WEIGHT) dst->weight = src->weight;
    unsigned breaks = (src->mask & CSS_BREAK_BEFORE ? HTML_BREAK_BEFORE : 0) |
                      (src->mask & CSS_BREAK_AFTER ? HTML_BREAK_AFTER : 0);
    dst->page_break = (uint8_t)((dst->page_break & ~breaks) | (src->page_break & breaks));
    dst->mask |= src->mask;
}

// font-family 是候选列表，取第一个解析得出来的名字；都不认得就回落到系统字体。
// 引号、空格、逗号都要吃掉，否则 "zdy1", serif 这种写法会整串匹配不上。
// A font-family is a candidate list: take the first name the map knows, otherwise fall back
// to the system face. Quotes, spaces and commas are stripped, or `"zdy1", serif` would
// never match a name.
static uint8_t font_family_slot(const writer_t* w, const char* value, size_t len) {
    if (w->fonts == NULL || w->fonts->resolve == NULL) return 0;
    for (size_t i = 0; i < len;) {
        while (i < len && (ascii_space((unsigned char)value[i]) || value[i] == ',')) ++i;
        size_t start = i;
        while (i < len && value[i] != ',') ++i;
        size_t stop = i;
        while (stop > start && ascii_space((unsigned char)value[stop - 1])) --stop;
        if (stop > start && (value[start] == '\'' || value[start] == '"')) {
            char quote = value[start++];
            if (stop > start && value[stop - 1] == quote) --stop;
        }
        if (stop > start) {
            uint8_t slot = w->fonts->resolve(w->fonts->ctx, value + start, stop - start);
            if (slot != 0) return slot;
        }
    }
    return 0;
}

static uint8_t css_length_percent(const char* value, size_t len) {
    while (len && ascii_space((unsigned char)*value)) { ++value; --len; }
    char number[20];
    size_t n = 0;
    while (n < len && n + 1 < sizeof(number) &&
           ((value[n] >= '0' && value[n] <= '9') || value[n] == '.')) {
        number[n] = value[n]; ++n;
    }
    number[n] = 0;
    if (!n) return 0;
    double amount = strtod(number, NULL), percent = amount * 100.0;
    const char* unit = value + n;
    size_t units = len - n;
    while (units && ascii_space((unsigned char)*unit)) { ++unit; --units; }
    if (units >= 2 && !strncasecmp(unit, "px", 2)) percent = amount * 100.0 / 16.0;
    else if (units >= 2 && !strncasecmp(unit, "pt", 2)) percent = amount * 100.0 / 12.0;
    else if (units >= 1 && *unit == '%') percent = amount;
    if (percent < 0) percent = 0;
    if (percent > 250) percent = 250;
    return (uint8_t)(percent + 0.5);
}

static void css_declarations(writer_t* w, const char* at, const char* end, css_style_t* style) {
    while (at < end) {
        while (at < end && (ascii_space((unsigned char)*at) || *at == ';')) ++at;
        const char* key = at;
        while (at < end && *at != ':' && *at != ';') ++at;
        if (at == end || *at != ':') { while (at < end && *at++ != ';') {} continue; }
        const char* key_end = at++;
        while (key_end > key && ascii_space((unsigned char)key_end[-1])) --key_end;
        while (at < end && ascii_space((unsigned char)*at)) ++at;
        const char* value = at;
        while (at < end && *at != ';') ++at;
        const char* value_end = at;
        while (value_end > value && ascii_space((unsigned char)value_end[-1])) --value_end;
        size_t kn = (size_t)(key_end - key), vn = (size_t)(value_end - value);
        if (kn == 10 && !strncasecmp(key, "text-align", 10)) {
            style->align = vn == 6 && !strncasecmp(value, "center", 6) ? 1 :
                           vn == 5 && !strncasecmp(value, "right", 5) ? 2 : 0;
            style->mask |= CSS_ALIGN;
        } else if (kn == 11 && !strncasecmp(key, "text-indent", 11)) {
            style->indent = css_length_percent(value, vn); style->mask |= CSS_INDENT;
        } else if (kn == 10 && !strncasecmp(key, "margin-top", 10)) {
            style->before = css_length_percent(value, vn); style->mask |= CSS_BEFORE;
        } else if (kn == 13 && !strncasecmp(key, "margin-bottom", 13)) {
            style->after = css_length_percent(value, vn); style->mask |= CSS_AFTER;
        } else if (kn == 11 && !strncasecmp(key, "font-family", 11)) {
            style->family = font_family_slot(w, value, vn);
            style->mask |= CSS_FAMILY;
            // 只有真的解析出字体才开 run 表：认得名字才值得逐段记，否则白花内存。
            // Runs start only once a name really resolves; an unmatched family is not worth
            // recording span by span.
            if (style->family != 0) w->family_rules = true;
        } else if (kn == 9 && !strncasecmp(key, "font-size", 9)) {
            uint8_t size = css_length_percent(value, vn);
            if (size) { style->size = size; style->mask |= CSS_SIZE; }
        } else if (kn == 11 && !strncasecmp(key, "font-weight", 11)) {
            uint8_t weight = 0;
            if (vn == 4 && !strncasecmp(value, "bold", 4)) weight = 7;
            else if (vn == 6 && !strncasecmp(value, "normal", 6)) weight = 4;
            else if (vn == 3 && value[0] >= '1' && value[0] <= '9' &&
                     value[1] == '0' && value[2] == '0') weight = value[0] - '0';
            if (weight) { style->weight = weight; style->mask |= CSS_WEIGHT; }
        } else {
            if (kn > 5 && !strncasecmp(key, "page-", 5)) { key += 5; kn -= 5; }
            unsigned flag = kn == 12 && !strncasecmp(key,"break-before",12) ? HTML_BREAK_BEFORE :
                            kn == 11 && !strncasecmp(key,"break-after",11) ? HTML_BREAK_AFTER : 0;
            if (!flag) continue;
            size_t token = 0;
            while (token < vn && !ascii_space((unsigned char)value[token]) && value[token]!='!') ++token;
            const bool forced = (token==4 && !strncasecmp(value,"page",4)) ||
                                (token==6 && !strncasecmp(value,"always",6));
            style->mask |= flag==HTML_BREAK_BEFORE ? CSS_BREAK_BEFORE : CSS_BREAK_AFTER;
            style->page_break = (uint8_t)((style->page_break & ~flag) | (forced ? flag : 0));
        }
    }
}

static void css_add_rule(writer_t* w, const char* selector, size_t len, const css_style_t* style) {
    while (len && ascii_space((unsigned char)*selector)) { ++selector; --len; }
    while (len && ascii_space((unsigned char)selector[len - 1])) --len;
    if (!len || len > 95 || w->rule_count == CSS_RULE_MAX || !style->mask) return;
    unsigned specificity = 0, parts = 1;
    bool scoped = false, token = true;
    for (size_t i = 0; i < len; ++i) {
        unsigned char c = (unsigned char)selector[i];
        if (ascii_space(c) || c == '>') { scoped = true; token = true; continue; }
        // 不支持的选择器整体忽略，绝不把局部规则降成全局规则。
        // Ignore unsupported selectors as a whole, never broaden a scoped rule into a global rule.
        if (!(name_char(c) && c != ':') && c != '.' && c != '#' && c != '*') return;
        if (token) { if (++parts > 9) return; token = false; if (c != '.' && c != '#' && c != '*') ++specificity; }
        if (c == '.') specificity += 16;
        if (c == '#') specificity += 256;
    }
    css_rule_t* rule = &w->rules[w->rule_count++];
    rule->selector = selector;
    rule->length = len;
    rule->specificity = specificity;
    w->scoped_rules |= scoped;
    rule->style = *style;
}

static void css_parse_rules(writer_t* w, const char* at, const char* end) {
    while (at < end) {
        while (at < end && ascii_space((unsigned char)*at)) ++at;
        if (end - at >= 2 && at[0] == '/' && at[1] == '*') {
            const char* close = bounded_case_find(at + 2, end, "*/");
            at = close ? close + 2 : end;
            continue;
        }
        if (at < end && *at == '@') {
            const char* semi = memchr(at, ';', (size_t)(end - at));
            const char* brace = memchr(at, '{', (size_t)(end - at));
            if (semi && (!brace || semi < brace)) { at = semi + 1; continue; }
        }
        const char* open = at;
        while (open < end && *open != '{') ++open;
        if (open == end) break;
        const char* shut = memchr(open + 1, '}', (size_t)(end - open - 1));
        if (!shut) break;
        css_style_t style = {0};
        // at-rule 里的 font-family 是在给字体本身命名（@font-face），不是正文选字体；
        // 采进来只会让每个块都白记一段 run，而且选择器本来就会被下面的规则过滤掉。
        // A font-family inside an at-rule (@font-face) names the face itself rather than
        // selecting one for body text; taking it would add a useless run to every block, and
        // the selector is rejected by the rule filter anyway.
        if (*at != '@') css_declarations(w, open + 1, shut, &style);
        const char* selector = at;
        while (selector < open) {
            const char* comma = memchr(selector, ',', (size_t)(open - selector));
            const char* selector_end = comma ? comma : open;
            css_add_rule(w, selector, (size_t)(selector_end - selector), &style);
            selector = comma ? comma + 1 : open;
        }
        at = shut + 1;
    }
}

static void css_parse_styles(writer_t* w, const char* html, size_t len) {
    const char* at = html;
    const char* end = html + len;
    while ((at = bounded_case_find(at, end, "<style"))) {
        const char* body = memchr(at, '>', (size_t)(end - at));
        if (!body) break;
        ++body;
        const char* close = bounded_case_find(body, end, "</style");
        if (!close) break;
        css_parse_rules(w, body, close);
        at = close + 7;
    }
}

static bool attr_value(const char* at, const char* end, const char* wanted,
                       const char** value_out, size_t* length_out) {
    size_t wanted_len = strlen(wanted);
    while (at < end) {
        while (at < end && (ascii_space((unsigned char)*at) || *at == '/')) ++at;
        const char* name = at;
        while (at < end && name_char((unsigned char)*at)) ++at;
        size_t n = (size_t)(at - name);
        while (at < end && ascii_space((unsigned char)*at)) ++at;
        if (at >= end || *at++ != '=') continue;
        while (at < end && ascii_space((unsigned char)*at)) ++at;
        if (at >= end) break;
        char quote = (*at == '\'' || *at == '"') ? *at++ : 0;
        const char* value = at;
        while (at < end && (quote ? *at != quote : !ascii_space((unsigned char)*at) && *at != '>')) ++at;
        size_t length = (size_t)(at - value);
        if (quote && at < end) ++at;
        if (n == wanted_len && !strncasecmp(name, wanted, n)) {
            *value_out = value; *length_out = length; return true;
        }
    }
    return false;
}

static bool class_has(const char* classes, size_t len, const char* wanted) {
    size_t n = strlen(wanted);
    for (size_t i = 0; i < len;) {
        while (i < len && ascii_space((unsigned char)classes[i])) ++i;
        size_t start = i;
        while (i < len && !ascii_space((unsigned char)classes[i])) ++i;
        if (i - start == n && !strncasecmp(classes + start, wanted, n)) return true;
    }
    return false;
}

// 语义目录/版权容器只标记来源，仍保留原文供阅读；不把目录链接当章节。
// Tag navigation/front-matter provenance without hiding its text or treating links as chapters.
static bool auxiliary_tag(const char* name, const char* at, const char* end) {
    if (name_equal(name, "nav")) return true;
    static const char* const attrs[] = {"epub:type", "type", "role", "id", "class"};
    static const char* const tokens[] = {"toc", "contents", "doc-toc", "copyright", "doc-copyright",
        "titlepage", "cover", "frontmatter", "colophon", "imprint", "dedication", "abstract",
        "preface", "foreword", "introduction", "doc-preface", "doc-foreword", "doc-introduction"};
    for (size_t a = 0; a < sizeof(attrs) / sizeof(attrs[0]); ++a) {
        const char* value = NULL; size_t length = 0;
        if (!attr_value(at, end, attrs[a], &value, &length)) continue;
        for (size_t t = 0; t < sizeof(tokens) / sizeof(tokens[0]); ++t)
            if (class_has(value, length, tokens[t])) return true;
    }
    return false;
}

static bool void_tag(const char* name) {
    static const char* const tags[] = {"br", "hr", "img", "image", "svg:image", "meta", "link",
        "input", "area", "base", "col", "embed", "param", "source", "track", "wbr"};
    for (size_t i = 0; i < sizeof(tags) / sizeof(tags[0]); ++i)
        if (name_equal(name, tags[i])) return true;
    return false;
}

// 有界祖先链匹配后代和直接子代，选择器与属性借用本次解析的输入。
// Match descendants and direct children against a bounded ancestor chain; borrow this parse's input.
static bool css_compound(const char *selector, size_t len, const char *tag,
                         const char *attrs, const char *end) {
    size_t i = 0;
    while (i < len && selector[i] != '.' && selector[i] != '#') ++i;
    if (i && !(i == 1 && selector[0] == '*') &&
        (strlen(tag) != i || strncasecmp(selector, tag, i))) return false;
    while (i < len) {
        char kind = selector[i++]; size_t start = i;
        while (i < len && selector[i] != '.' && selector[i] != '#') ++i;
        if (i == start || i - start >= 96) return false;
        char token[96]; memcpy(token, selector + start, i - start); token[i - start] = 0;
        const char *value = NULL; size_t length = 0;
        if (!attr_value(attrs, end, kind == '#' ? "id" : "class", &value, &length)) return false;
        if (kind == '#' ? (length != i - start || memcmp(value, token, length)) :
                         !class_has(value, length, token)) return false;
    }
    return true;
}
static bool css_scope_match(const writer_t *w, const char *s, size_t len,
                            const char *tag, const char *attrs, const char *end,
                            size_t parent, unsigned budget, unsigned *work) {
    if (!budget || !len || !*work) return false;
    --*work;
    size_t begin = len;
    while (begin && !ascii_space((unsigned char)s[begin - 1]) && s[begin - 1] != '>') --begin;
    if (!css_compound(s + begin, len - begin, tag, attrs, end)) return false;
    size_t remaining = begin;
    while (remaining && ascii_space((unsigned char)s[remaining - 1])) --remaining;
    bool child = remaining && s[remaining - 1] == '>';
    if (child) --remaining;
    while (remaining && ascii_space((unsigned char)s[remaining - 1])) --remaining;
    if (!remaining) return !child;
    if (!w->ancestors || parent > CSS_ANCESTOR_MAX) return false;
    while (parent) {
        const css_node_t *node = &w->ancestors[--parent];
        if (css_scope_match(w, s, remaining, node->tag, node->attrs, node->end, parent, budget - 1, work)) return true;
        if (child) break;
    }
    return false;
}
static css_style_t style_for(writer_t* w, const char* tag, const char* attrs, const char* attrs_end) {
    css_style_t out = {0};
    unsigned priorities[9] = {0};
    const unsigned visual = CSS_ALIGN | CSS_BEFORE | CSS_AFTER | CSS_FAMILY | CSS_SIZE | CSS_WEIGHT;
    const char *align = NULL; size_t align_len = 0;
    const bool html_align = name_equal(tag, "center") || attr_value(attrs, attrs_end, "align", &align, &align_len);
    if (html_align) {
        out.align = !align || (align_len == 6 && !strncasecmp(align, "center", 6)) ? 1 :
                    align_len == 5 && !strncasecmp(align, "right", 5) ? 2 : 0;
        out.mask = CSS_ALIGN | CSS_AUTHORED | CSS_HEADING_LAYOUT | CSS_LOCAL_ALIGN;
    }
    for (size_t i = 0; i < w->rule_count; ++i) {
        const css_rule_t *rule = &w->rules[i];
        bool body = rule->length == 4 && !strncasecmp(rule->selector, "body", 4);
        unsigned work = 1024;
        bool matches = body || css_scope_match(w, rule->selector, rule->length,
                                               tag, attrs, attrs_end, w->depth ? w->depth - 1 : 0, 8, &work);
        if (!matches) continue;
        css_style_t chosen = rule->style;
        if (body && html_align) chosen.mask &= ~CSS_ALIGN;
        if (body && !name_equal(tag,"body")) chosen.mask &= ~(CSS_BREAK_BEFORE | CSS_BREAK_AFTER);
        unsigned specificity = body ? 0 : rule->specificity;
        for (unsigned bit = 0; bit < 9; ++bit) {
            if (!(chosen.mask & (1u << bit))) continue;
            if (specificity < priorities[bit]) chosen.mask &= ~(1u << bit);
            else priorities[bit] = specificity;
        }
        if (!body && (chosen.mask & visual)) chosen.mask |= CSS_AUTHORED | CSS_HEADING_LAYOUT;
        if (!body && (chosen.mask & CSS_ALIGN)) chosen.mask |= CSS_LOCAL_ALIGN;
        css_apply(&out, &chosen);
    }
    const char *inline_css = NULL; size_t inline_len = 0;
    if (attr_value(attrs, attrs_end, "style", &inline_css, &inline_len)) {
        css_style_t inline_style = {0};
        css_declarations(w, inline_css, inline_css + inline_len, &inline_style);
        if (inline_style.mask & visual) inline_style.mask |= CSS_AUTHORED | CSS_HEADING_LAYOUT;
        if (inline_style.mask & CSS_ALIGN) inline_style.mask |= CSS_LOCAL_ALIGN;
        css_apply(&out, &inline_style);
    }
    if (out.page_break) out.mask |= CSS_HEADING_LAYOUT;
    return out;
}

void html_text_free(html_text_t* text) {
    if (!text) return;
    free(text->utf8);
    free(text->blocks);
    for (size_t i = 0; i < text->image_count; ++i) free(text->images[i]);
    free(text->images);
    free(text->runs);
    html_notes_free(text->notes, text->note_count);
    *text = (html_text_t){0};
}

void html_notes_free(html_note_t* notes, size_t count) {
    if (!notes) return;
    for (size_t i = 0; i < count; ++i) free(notes[i].owned_text);
    free(notes);
}

static esp_err_t reserve_text(writer_t* w, size_t extra) {
    if (extra > HTML_TEXT_MAX_BYTES - w->text.len) return ESP_ERR_INVALID_SIZE;
    size_t need = w->text.len + extra + 1;
    if (need <= w->text_cap) return ESP_OK;
    size_t cap = w->text_cap ? w->text_cap : 256;
    while (cap < need) {
        if (cap > (HTML_TEXT_MAX_BYTES + 1) / 2) { cap = HTML_TEXT_MAX_BYTES + 1; break; }
        cap *= 2;
    }
    char* text = heap_caps_realloc(w->text.utf8, cap, PSRAM_CAPS);
    if (!text) return ESP_ERR_NO_MEM;
    w->text.utf8 = text;
    w->text_cap = cap;
    return ESP_OK;
}

// 收一段：把当前 run 从 run_start 补到已写入的块尾。只有书里真的出现过 font-family
// 才记，所以没有内嵌字体的书不花这份内存。
// Close one span from run_start to the bytes already written. Runs are only recorded once a
// font-family actually appeared, so books without embedded faces pay nothing.
static esp_err_t run_open(writer_t* w) {
    if (!w->family_rules) return ESP_OK;
    if (w->text.run_count == w->run_cap) {
        // 到顶就不再切段：run 表仍完整覆盖整块，只是整块用首段的字体。
        // At the cap we stop splitting: the table still covers the block, which then uses the
        // first span's face.
        if (w->run_cap >= HTML_RUN_MAX) return ESP_OK;
        size_t cap = w->run_cap ? w->run_cap * 2 : 64;
        if (cap > HTML_RUN_MAX) cap = HTML_RUN_MAX;
        html_run_t* runs = heap_caps_realloc(w->text.runs, cap * sizeof(*runs), PSRAM_CAPS);
        if (!runs) return ESP_ERR_NO_MEM;
        w->text.runs = runs;
        w->run_cap = cap;
    }
    w->text.runs[w->text.run_count++] = (html_run_t){
        .offset = w->run_start,
        .len = w->text.len - w->start - w->run_start,
        .slot = w->run_slot,
    };
    return ESP_OK;
}

static esp_err_t finish_block(writer_t* w, bool line_break) {
    w->space = false;
    if (!w->active) {
        // 段尾 br 没有后续文字时，结束标签仍需收回整段的段后距。
        // A trailing br with no following text still keeps the paragraph's closing margin.
        if (!line_break && w->text.count) {
            blk_t* last = &w->text.blocks[w->text.count - 1];
            if (last->line_break_after) {
                last->line_break_after = false;
                last->margin_after_percent = w->current_style.after;
                last->page_break |= w->current_style.page_break & HTML_BREAK_AFTER;
            }
        }
        return ESP_OK;
    }
    if (w->text.count == HTML_TEXT_MAX_BLOCKS) return ESP_ERR_INVALID_SIZE;
    esp_err_t run_err = run_open(w);
    if (run_err != ESP_OK) return run_err;
    if (w->text.count == w->block_cap) {
        size_t cap = w->block_cap ? w->block_cap * 2 : 32;
        if (cap > HTML_TEXT_MAX_BLOCKS) cap = HTML_TEXT_MAX_BLOCKS;
        blk_t* blocks = heap_caps_realloc(w->text.blocks, cap * sizeof(*blocks), PSRAM_CAPS);
        if (!blocks) return ESP_ERR_NO_MEM;
        w->text.blocks = blocks;
        w->block_cap = cap;
    }
    w->text.blocks[w->text.count++] = (blk_t){
        .offset = w->start, .len = w->text.len - w->start, .heading = w->block_heading, .image = -1,
        .heading_level = w->block_heading_level, .linked = w->block_linked,
        .auxiliary = w->block_auxiliary,
        .authored_style = (w->block_style.mask & CSS_AUTHORED) != 0 || w->run_slot != 0,
        .authored_heading_layout = (w->block_style.mask & CSS_HEADING_LAYOUT) != 0 || w->run_slot != 0,
        .font_percent = w->block_style.size,
        .font_weight = w->block_style.weight,
        .page_break = w->block_style.page_break & (line_break ? HTML_BREAK_BEFORE : (HTML_BREAK_BEFORE|HTML_BREAK_AFTER)),
        .align = w->block_style.align,
        .indent_percent = w->block_style.indent,
        .margin_before_percent = w->block_style.before,
        .margin_after_percent = line_break ? 0 : w->block_style.after,
        .line_break_after = line_break,
        .run_first = w->block_run_first,
        .run_count = w->text.run_count - w->block_run_first,
    };
    w->active = false;
    return ESP_OK;
}

static esp_err_t emit(writer_t* w, uint32_t cp) {
    if (cp == 0xa0 || (cp < 128 && ascii_space((unsigned char)cp))) {
        if (w->active) w->space = true;
        return ESP_OK;
    }
    char bytes[4];
    size_t n;
    if (cp < 0x80) { bytes[0] = (char)cp; n = 1; }
    else if (cp < 0x800) {
        bytes[0] = (char)(0xc0 | (cp >> 6)); bytes[1] = (char)(0x80 | (cp & 63)); n = 2;
    } else if (cp < 0x10000) {
        bytes[0] = (char)(0xe0 | (cp >> 12)); bytes[1] = (char)(0x80 | ((cp >> 6) & 63));
        bytes[2] = (char)(0x80 | (cp & 63)); n = 3;
    } else {
        bytes[0] = (char)(0xf0 | (cp >> 18)); bytes[1] = (char)(0x80 | ((cp >> 12) & 63));
        bytes[2] = (char)(0x80 | ((cp >> 6) & 63)); bytes[3] = (char)(0x80 | (cp & 63)); n = 4;
    }
    bool separator = !w->active && w->text.count > 0;
    esp_err_t err = reserve_text(w, n + (separator || w->space ? 1 : 0));
    if (err != ESP_OK) return err;
    if (!w->active) {
        if (separator) w->text.utf8[w->text.len++] = '\n';
        w->start = w->text.len;
        w->active = true;
        w->block_heading = w->heading;
        w->block_heading_level = w->heading_level;
        w->block_linked = true;
        w->block_auxiliary = false;
        w->block_style = w->current_style;
        w->block_run_first = w->text.run_count;
        w->run_start = 0;
        w->run_slot = w->family;
    } else if (w->space) w->text.utf8[w->text.len++] = ' ';
    w->space = false;
    w->block_linked &= w->link_depth != 0;
    w->block_auxiliary |= w->auxiliary_depth != 0;
    if (w->family != w->run_slot) {
        esp_err_t run_err = run_open(w);
        if (run_err != ESP_OK) return run_err;
        w->run_start = w->text.len - w->start;
        w->run_slot = w->family;
    }
    memcpy(w->text.utf8 + w->text.len, bytes, n);
    w->text.len += n;
    return ESP_OK;
}

// 实体查找有固定上限；未知名称原样保留，非法数值替换为 U+FFFD。
// Bound entity lookahead; preserve unknown names and replace invalid numeric values with U+FFFD.
static size_t entity(const char* s, size_t len, uint32_t* cp) {
    size_t end = 1;
    while (end < len && end <= 32 && s[end] != ';' && !ascii_space((unsigned char)s[end]) && s[end] != '&' && s[end] != '<') end++;
    if (end >= len || end > 32 || s[end] != ';') return 0;
    static const struct { const char* name; uint32_t cp; } names[] = {
        {"amp", '&'}, {"lt", '<'}, {"gt", '>'}, {"quot", '"'}, {"apos", '\''}, {"nbsp", ' '},
    };
    if (end > 2 && s[1] == '#') {
        size_t i = 2;
        unsigned base = 10;
        if (i < end && (s[i] == 'x' || s[i] == 'X')) { base = 16; i++; }
        if (i == end) return 0;
        uint32_t value = 0;
        bool overflow = false;
        for (; i < end; i++) {
            unsigned char c = lower((unsigned char)s[i]);
            unsigned digit = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : 255;
            if (digit >= base) return 0;
            if (value > (0x10ffffu - digit) / base) overflow = true;
            else if (!overflow) value = value * base + digit;
        }
        *cp = overflow || !value || (value >= 0xd800 && value <= 0xdfff) ? 0xfffd : value;
        return end + 1;
    }
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
        if (strlen(names[i].name) == end - 1 && memcmp(s + 1, names[i].name, end - 1) == 0) {
            *cp = names[i].cp;
            return end + 1;
        }
    }
    return 0;
}

static size_t utf8(const char* s, size_t len, uint32_t* cp) {
    if (!len) return 0;
    const unsigned char* p = (const unsigned char*)s;
    if (p[0] && p[0] < 0x80) { *cp = p[0]; return 1; }
    size_t n = p[0] >= 0xc2 && p[0] <= 0xdf ? 2 : p[0] >= 0xe0 && p[0] <= 0xef ? 3 : p[0] >= 0xf0 && p[0] <= 0xf4 ? 4 : 0;
    if (!n || n > len) return 0;
    uint32_t value = p[0] & (0x7f >> n);
    for (size_t i = 1; i < n; i++) {
        if ((p[i] & 0xc0) != 0x80) return 0;
        value = (value << 6) | (p[i] & 63);
    }
    if ((n == 2 && value < 0x80) || (n == 3 && value < 0x800) || (n == 4 && value < 0x10000) ||
        value > 0x10ffff || (value >= 0xd800 && value <= 0xdfff)) return 0;
    *cp = value;
    return n;
}

static bool block_tag(const char* name) {
    static const char* const tags[] = {"p", "div", "li", "tr", "br", "hr", "blockquote", "center"};
    if (name[0] == 'h' && name[1] >= '1' && name[1] <= '6' && !name[2]) return true;
    for (size_t i = 0; i < sizeof(tags) / sizeof(tags[0]); i++) if (name_equal(name, tags[i])) return true;
    return false;
}

// 识别常见惰性图片属性及 SVG 引用，并解码路径中的 XML 实体。
// Recognize common lazy image attributes and SVG references, decoding XML entities in paths.
static bool image_attr(const char* at, const char* end, bool object,
                       char path[HTML_IMAGE_PATH_MAX + 1]) {
    static const char* const image_names[] = {
        "data-src", "data-original", "data-lazy-src", "src", "xlink:href", "href", "srcset", "data-srcset"
    };
    const char* value = NULL; size_t length = 0;
    if (object) {
        if (!attr_value(at, end, "data", &value, &length)) return false;
    } else {
        for (size_t i = 0; i < sizeof(image_names) / sizeof(image_names[0]); ++i) {
            if (attr_value(at, end, image_names[i], &value, &length) && length &&
                !(length >= 5 && !strncasecmp(value, "data:", 5))) {
                if (strstr(image_names[i], "srcset")) {
                    while (length && ascii_space((unsigned char)*value)) { ++value; --length; }
                    size_t n = 0;
                    while (n < length && !ascii_space((unsigned char)value[n]) && value[n] != ',') ++n;
                    length = n;
                }
                break;
            }
        }
    }
    if (!value || !length || length > HTML_IMAGE_PATH_MAX) return false;
    size_t used = 0;
    for (size_t i = 0; i < length;) {
        uint32_t cp = 0;
        size_t consumed = value[i] == '&' ? entity(value + i, length - i, &cp) : 0;
        if (consumed) {
            char bytes[4]; size_t count = 0;
            if (cp < 0x80) bytes[count++] = (char)cp;
            else if (cp < 0x800) {
                bytes[count++] = (char)(0xc0 | (cp >> 6));
                bytes[count++] = (char)(0x80 | (cp & 63));
            } else if (cp < 0x10000) {
                bytes[count++] = (char)(0xe0 | (cp >> 12));
                bytes[count++] = (char)(0x80 | ((cp >> 6) & 63));
                bytes[count++] = (char)(0x80 | (cp & 63));
            } else {
                bytes[count++] = (char)(0xf0 | (cp >> 18));
                bytes[count++] = (char)(0x80 | ((cp >> 12) & 63));
                bytes[count++] = (char)(0x80 | ((cp >> 6) & 63));
                bytes[count++] = (char)(0x80 | (cp & 63));
            }
            if (used + count > HTML_IMAGE_PATH_MAX) return false;
            memcpy(path + used, bytes, count); used += count; i += consumed;
        } else {
            if (used == HTML_IMAGE_PATH_MAX) return false;
            path[used++] = value[i++];
        }
    }
    path[used] = 0;
    return used != 0;
}

// 追加图片条目，返回序号；调用方决定它是块级图还是行内注号。
// Append an image entry and return its index; the caller decides block image vs inline marker.
static esp_err_t add_image_entry(writer_t* w, const char* path, int* index) {
    if (w->text.image_count == HTML_IMAGE_MAX) return ESP_OK;
    char** images = heap_caps_realloc(w->text.images, (w->text.image_count + 1) * sizeof(char*), PSRAM_CAPS);
    if (!images) return ESP_ERR_NO_MEM;
    w->text.images = images;
    size_t n = strlen(path) + 1;
    char* copy = heap_caps_malloc(n, PSRAM_CAPS);
    if (!copy) return ESP_ERR_NO_MEM;
    memcpy(copy, path, n);
    w->text.images[w->text.image_count] = copy;
    if (index) *index = (int)w->text.image_count;
    ++w->text.image_count;
    return ESP_OK;
}

static esp_err_t add_image(writer_t* w, const char* path) {
    if (w->text.image_count == HTML_IMAGE_MAX) return ESP_OK;
    esp_err_t err = finish_block(w, false);
    if (err != ESP_OK) return err;
    int index = 0;
    err = add_image_entry(w, path, &index);
    if (err != ESP_OK) return err;
    err = emit(w, 0xfffc);
    if (err != ESP_OK) return err;
    err = finish_block(w, false);
    if (err == ESP_OK) w->text.blocks[w->text.count - 1].image = index;
    return err;
}

// 行内注号：图片不拆段，只在正文流里放占位符，排版把它当 1em 行内图标。
// Inline footnote marker: keep the paragraph, emit a placeholder so layout reserves 1em in the line.
static esp_err_t add_inline_image(writer_t* w, const char* path) {
    if (w->text.image_count == HTML_IMAGE_MAX) return ESP_OK;
    int index = 0;
    esp_err_t err = add_image_entry(w, path, &index);
    if (err != ESP_OK) return err;
    w->note_marker = w->text.len;
    err = emit(w, 0xfffc);
    if (err != ESP_OK) return err;
    if (w->note_open && w->note_image < 0) w->note_image = index;
    return ESP_OK;
}

static size_t decode_xml_entities_copy(const char* src, size_t src_len, char* dst, size_t cap) {
    if (!dst || !cap) return 0;
    size_t out = 0;
    for (size_t i = 0; i < src_len && out + 4 < cap;) {
        uint32_t cp = 0;
        size_t n = src[i] == '&' ? entity(src + i, src_len - i, &cp) : 0;
        if (!n) {
            dst[out++] = src[i++];
            continue;
        }
        i += n;
        if (cp < 0x80) dst[out++] = (char)cp;
        else if (cp < 0x800) {
            dst[out++] = (char)(0xc0 | (cp >> 6));
            dst[out++] = (char)(0x80 | (cp & 0x3f));
        } else if (cp < 0x10000) {
            dst[out++] = (char)(0xe0 | (cp >> 12));
            dst[out++] = (char)(0x80 | ((cp >> 6) & 0x3f));
            dst[out++] = (char)(0x80 | (cp & 0x3f));
        } else {
            dst[out++] = (char)(0xf0 | (cp >> 18));
            dst[out++] = (char)(0x80 | ((cp >> 12) & 0x3f));
            dst[out++] = (char)(0x80 | ((cp >> 6) & 0x3f));
            dst[out++] = (char)(0x80 | (cp & 0x3f));
        }
    }
    dst[out] = 0;
    return out;
}

static bool note_push_ref(writer_t* w, const html_note_ref_t* ref) {
    if (w->note_ref_count >= HTML_NOTE_REF_MAX) return false;
    if (w->note_ref_count == w->note_ref_cap) {
        size_t cap = w->note_ref_cap ? w->note_ref_cap * 2 : 16;
        if (cap > HTML_NOTE_REF_MAX) cap = HTML_NOTE_REF_MAX;
        html_note_ref_t* grown = heap_caps_realloc(w->note_refs, cap * sizeof(*grown), PSRAM_CAPS);
        if (!grown) return false;
        w->note_refs = grown;
        w->note_ref_cap = cap;
    }
    w->note_refs[w->note_ref_count++] = *ref;
    return true;
}

static bool note_push_id(writer_t* w, const char* id, size_t id_len, size_t start, size_t end, size_t depth) {
    if (!id_len || id_len >= HTML_NOTE_ID_CAP || w->note_id_count >= HTML_NOTE_ID_MAX) return false;
    if (w->note_id_count == w->note_id_cap) {
        size_t cap = w->note_id_cap ? w->note_id_cap * 2 : 32;
        if (cap > HTML_NOTE_ID_MAX) cap = HTML_NOTE_ID_MAX;
        html_note_id_t* grown = heap_caps_realloc(w->note_ids, cap * sizeof(*grown), PSRAM_CAPS);
        if (!grown) return false;
        w->note_ids = grown;
        w->note_id_cap = cap;
    }
    html_note_id_t* dst = &w->note_ids[w->note_id_count++];
    memcpy(dst->id, id, id_len);
    dst->id[id_len] = 0;
    dst->start = start;
    dst->end = end;
    dst->depth = depth;
    return true;
}

static int ext_note_lookup(const writer_t* w, const char* href, size_t href_len) {
    if (!w->ext_notes || !href_len) return -1;
    for (size_t i = 0; i < w->ext_note_count; ++i) {
        const char* h = w->ext_notes[i].href;
        if (!h) continue;
        if (strlen(h) == href_len && !memcmp(h, href, href_len)) return (int)i;
    }
    if (memchr(href, '&', href_len)) {
        char decoded[256];
        size_t dlen = decode_xml_entities_copy(href, href_len, decoded, sizeof(decoded));
        for (size_t i = 0; i < w->ext_note_count; ++i) {
            const char* h = w->ext_notes[i].href;
            if (!h) continue;
            if (strlen(h) == dlen && !memcmp(h, decoded, dlen)) return (int)i;
        }
    }
    return -1;
}

static uint32_t note_decode_cp_at(const char* s, size_t avail, size_t* step) {
    uint32_t cp = 0;
    size_t n = utf8(s, avail, &cp);
    if (!n) { *step = 1; return 0; }
    *step = n;
    return cp;
}

static uint32_t note_matching_closer(uint32_t open_cp) {
    switch (open_cp) {
        case '[': return ']';
        case '(': return ')';
        case '{': return '}';
        case 0xff3b: return 0xff3d; // ［］
        case 0x3014: return 0x3015; // 〔〕
        case 0xff08: return 0xff09; // （）
        case 0x3010: return 0x3011; // 【】
        case 0x300c: return 0x300d; // 「」
        default: return 0;
    }
}

static uint32_t note_matching_opener(uint32_t close_cp) {
    switch (close_cp) {
        case ']': return '[';
        case ')': return '(';
        case '}': return '{';
        case 0xff3d: return 0xff3b;
        case 0x3015: return 0x3014;
        case 0xff09: return 0xff08;
        case 0x3011: return 0x3010;
        case 0x300d: return 0x300c;
        default: return 0;
    }
}

static bool note_is_short_badge(const char* s, size_t len) {
    if (!len || len > 16) return false;
    int core = 0;
    for (size_t i = 0; i < len;) {
        size_t step = 0;
        uint32_t cp = note_decode_cp_at(s + i, len - i, &step);
        i += step;
        if (!cp) return false;
        if (cp <= ' ' || cp == 0xa0 || cp == 0x200b || cp == 0xfeff ||
            note_matching_closer(cp) || note_matching_opener(cp)) continue;
        bool ok = (cp >= '0' && cp <= '9') || (cp >= 0xff10 && cp <= 0xff19) ||
                  (cp >= 0x2460 && cp <= 0x249b) || (cp >= 0x2776 && cp <= 0x277f) ||
                  cp == 0x6ce8 || cp == '*' || cp == 0x2020 || cp == 0x2021 ||
                  cp == 0x203b || cp == 0x00a7;
        if (!ok || ++core > 4) return false;
    }
    return core > 0;
}

// 吸收紧贴短注号外侧的配对括号（兼容 [<a href="#n">12</a>]、<a href="#n">[12</a>]、<a href="#n">12]</a>）。
// Expand short text markers to absorb adjacent matching brackets left outside the <a> tag.
static void expand_note_marker_brackets(const char* utf8, size_t text_len,
                                        size_t* marker_off, size_t* marker_len) {
    size_t start = *marker_off, mlen = *marker_len;
    if (!mlen || start + mlen > text_len) return;
    if (!note_is_short_badge(utf8 + start, mlen)) return;
    size_t end = start + mlen;
    size_t fs = 0, ls = 0;
    uint32_t first_cp = note_decode_cp_at(utf8 + start, mlen, &fs);
    size_t back = end;
    do { --back; } while (back > start && ((unsigned char)utf8[back] & 0xc0) == 0x80);
    uint32_t last_cp = note_decode_cp_at(utf8 + back, end - back, &ls);
    (void)ls;
    // Case 1: <a href>[12</a>] -> swallow trailing matching closer.
    uint32_t want_close = note_matching_closer(first_cp);
    if (want_close && last_cp != want_close && end < text_len) {
        size_t ns = 0;
        uint32_t next_cp = note_decode_cp_at(utf8 + end, text_len - end, &ns);
        if (next_cp == want_close) end += ns;
    }
    // Case 2: [<a href>12]</a> -> swallow leading matching opener.
    uint32_t want_open = note_matching_opener(last_cp);
    if (want_open && first_cp != want_open && start > 0) {
        size_t p = start;
        do { --p; } while (p > 0 && ((unsigned char)utf8[p] & 0xc0) == 0x80);
        size_t ps = 0;
        uint32_t prev_cp = note_decode_cp_at(utf8 + p, start - p, &ps);
        if (prev_cp == want_open && p + ps == start) start = p;
    }
    // Case 3: [<a href>12</a>] -> swallow paired brackets on both sides.
    if (start > 0 && end < text_len) {
        size_t p = start;
        do { --p; } while (p > 0 && ((unsigned char)utf8[p] & 0xc0) == 0x80);
        size_t ps = 0, ns = 0;
        uint32_t prev_cp = note_decode_cp_at(utf8 + p, start - p, &ps);
        uint32_t next_cp = note_decode_cp_at(utf8 + end, text_len - end, &ns);
        uint32_t pair_close = note_matching_closer(prev_cp);
        if (pair_close && p + ps == start && next_cp == pair_close) {
            start = p;
            end += ns;
        }
    }
    *marker_off = start;
    *marker_len = end - start;
}

static bool note_is_backlink_attr(const char* attrs, const char* end) {
    const char* v = NULL;
    size_t vlen = 0;
    if (attr_value(attrs, end, "epub:type", &v, &vlen) && bounded_case_find(v, v + vlen, "backlink"))
        return true;
    if (attr_value(attrs, end, "role", &v, &vlen) && bounded_case_find(v, v + vlen, "backlink"))
        return true;
    return false;
}

esp_err_t html_to_blocks_with_css_notes(const char* html, size_t len,
                                         const char* css, size_t css_len,
                                         const html_font_map_t* fonts,
                                         const char* anchor, size_t source_offset,
                                         const html_ext_note_t* ext, size_t ext_count,
                                         size_t* text_offset, html_text_t* out) {
    if (!out) return ESP_ERR_INVALID_ARG;
    *out = (html_text_t){0};
    if (text_offset) *text_offset = 0;
    if ((!html && len) || (!css && css_len)) return ESP_ERR_INVALID_ARG;
    if (len > HTML_TEXT_MAX_BYTES) return ESP_ERR_INVALID_SIZE;
    writer_t w = {0};
    w.fonts = fonts;
    w.ext_notes = ext;
    w.ext_note_count = ext_count;
    w.rules = heap_caps_malloc(CSS_RULE_MAX * sizeof(*w.rules), PSRAM_CAPS);
    if (w.rules == NULL) return ESP_ERR_NO_MEM;
    if (css_len) css_parse_rules(&w, css, css + css_len);
    if (len) css_parse_styles(&w, html, len);
    esp_err_t err = ESP_OK;
    if (w.scoped_rules) {
        w.ancestors = heap_caps_malloc(CSS_ANCESTOR_MAX * sizeof(*w.ancestors), PSRAM_CAPS);
        if (!w.ancestors) { free(w.rules); return ESP_ERR_NO_MEM; }
    }
    char skip[16] = "";
    bool resume_head = false;
    size_t pos = len >= 3 && memcmp(html, "\xef\xbb\xbf", 3) == 0 ? 3 : 0;
    while (pos < len) {
        if ((!skip[0] || name_equal(skip, "head")) && len - pos >= 4 && memcmp(html + pos, "<!--", 4) == 0) {
            pos += 4;
            while (len - pos >= 3 && memcmp(html + pos, "-->", 3)) pos++;
            pos = len - pos >= 3 ? pos + 3 : len;
            continue;
        }
        if (html[pos] == '<') {
            size_t tag_offset = pos;
            size_t at = pos + 1;
            bool closing = at < len && html[at] == '/';
            if (closing) at++;
            size_t start = at;
            while (at < len && name_char((unsigned char)html[at])) at++;
            char name[16] = "";
            size_t name_len = at - start;
            if (name_len < sizeof(name)) {
                for (size_t i = 0; i < name_len; i++) name[i] = (char)lower((unsigned char)html[start + i]);
            }
            bool head_child = name_equal(skip, "head") && !closing &&
                              (name_equal(name, "script") || name_equal(name, "style"));
            if (skip[0] && !head_child && (!closing || !name_equal(name, skip))) { pos++; continue; }
            bool declaration = start < len && (html[start] == '!' || html[start] == '?');
            unsigned char initial = start < len ? lower((unsigned char)html[start]) : 0;
            if ((name_len && initial >= 'a' && initial <= 'z') || declaration) {
                char quote = 0;
                size_t end = at;
                for (; end < len; end++) {
                    char c = html[end];
                    if (quote) { if (c == quote) quote = 0; }
                    else if (c == '\'' || c == '"') quote = c;
                    else if (c == '>') break;
                }
                if (end == len) { err = ESP_ERR_INVALID_RESPONSE; goto fail; }
                bool self_closing = end > at && html[end - 1] == '/';
                pos = end + 1;
                if (skip[0]) {
                    if (head_child) {
                        if (!self_closing) { memcpy(skip, name, sizeof(skip)); resume_head = true; }
                    } else if (resume_head) {
                        memcpy(skip, "head", 5);
                        resume_head = false;
                    } else skip[0] = 0;
                    continue;
                }
                // 在块结束之前保留其来源；关闭容器后不影响后面的正文块。
                // Preserve provenance until the block ends; closing a container must not taint later body text.
                if (closing) {
                    if (w.note_open && w.depth == w.note_depth) {
                        html_note_ref_t ref = {0};
                        memcpy(ref.id, w.note_target, sizeof(ref.id));
                        ref.id[sizeof(ref.id) - 1] = 0;
                        ref.marker = w.note_marker;
                        ref.marker_len = (w.note_image < 0 && w.text.len > w.note_marker)
                            ? (w.text.len - w.note_marker) : 0;
                        ref.image = w.note_image;
                        ref.ext = w.note_ext;
                        if (ref.ext >= 0 || strncmp(ref.id, "noteref", 7) != 0)
                            (void)note_push_ref(&w, &ref);
                        w.note_open = false;
                        w.note_ext = -1;
                    }
                    // 记录 id 元素的结束位置；条目保留到解析完成，供注号引用查找。
                    // Record the id element end; keep entries until parsing finishes so refs can resolve.
                    for (size_t q = w.note_id_count; q-- > 0;) {
                        if (w.note_ids[q].depth == w.depth && w.note_ids[q].end == SIZE_MAX)
                            w.note_ids[q].end = w.text.len;
                    }
                    if (w.depth == w.link_depth) w.link_depth = 0;
                    if (w.depth == w.auxiliary_depth) w.auxiliary_depth = 0;
                    if (w.depth) --w.depth;
                    if (w.family_rules && w.depth <= CSS_ANCESTOR_MAX)
                        w.family = w.depth ? w.family_at[w.depth - 1] : 0;
                } else if (self_closing) {
                    const char* idv = NULL;
                    size_t idlen = 0;
                    if (attr_value(html + at, html + end, "id", &idv, &idlen) ||
                        attr_value(html + at, html + end, "xml:id", &idv, &idlen) ||
                        attr_value(html + at, html + end, "name", &idv, &idlen)) {
                        char dec[HTML_NOTE_ID_CAP];
                        size_t dlen = decode_xml_entities_copy(idv, idlen, dec, sizeof(dec));
                        size_t id_pos = w.text.len + (!w.active && w.text.count ? 1 : 0);
                        (void)note_push_id(&w, dec, dlen, id_pos, id_pos, w.depth);
                    }
                } else if (!void_tag(name) &&
                           !name_equal(name, "head") && !name_equal(name, "script") && !name_equal(name, "style")) {
                    ++w.depth;
                    if (w.depth <= CSS_ANCESTOR_MAX) w.align_at[w.depth] = w.align_at[w.depth - 1];
                    // 内联标签也会换字体（<span class="num">），所以每层都算一次；本层没声明
                    // 就继承父层。没有 font-family 规则、标签也不带 style 时整段跳过，
                    // 正文一分钱不花；带 style 的标签只看属性、不跑整套选择器匹配。
                    // Inline tags switch faces too, so every level resolves; a level without a
                    // declaration inherits its parent's. With no font-family rule and no style
                    // attribute the step is skipped and body text pays nothing; a styled tag is
                    // only probed for the attribute instead of running the selector match.
                    bool want_family = w.family_rules;
                    if (!want_family && w.fonts != NULL && w.fonts->resolve != NULL) {
                        const char* probe = NULL;
                        size_t probe_len = 0;
                        want_family = attr_value(html + at, html + end, "style", &probe, &probe_len);
                    }
                    if (want_family && w.depth <= CSS_ANCESTOR_MAX) {
                        uint8_t parent = w.depth >= 2 ? w.family_at[w.depth - 2] : 0;
                        css_style_t level = style_for(&w, name, html + at, html + end);
                        w.family_at[w.depth - 1] =
                            (level.mask & CSS_FAMILY) ? level.family : parent;
                        w.family = w.family_at[w.depth - 1];
                    }
                    if (w.ancestors && w.depth <= CSS_ANCESTOR_MAX) {
                        css_node_t *node = &w.ancestors[w.depth - 1];
                        memcpy(node->tag, name, sizeof(node->tag));
                        node->attrs = html + at; node->end = html + end;
                    }
                    if (!w.auxiliary_depth && auxiliary_tag(name, html + at, html + end))
                        w.auxiliary_depth = w.depth;
                    const char* href = NULL; size_t href_len = 0;
                    if (!w.link_depth && name_equal(name, "a") &&
                        attr_value(html + at, html + end, "href", &href, &href_len) && href_len)
                        w.link_depth = w.depth;
                    // 以 # 开头的链接视为注号引用；同章带 id 的元素稍后给出注释文本。
                    // 带路径的 "文件#片段" (以及大章分片里的 "#片段") 命中跨文件脚注表时按注号处理。
                    // A '#fragment' link is a footnote reference; same-chapter ids or chunked ext
                    // entries supply the note text. A "file#fragment" link matches ext_notes.
                    if (!w.note_open && name_equal(name, "a") && href && href_len > 1 &&
                        !note_is_backlink_attr(html + at, html + end)) {
                        while (href_len && ascii_space((unsigned char)*href)) { ++href; --href_len; }
                        while (href_len && ascii_space((unsigned char)href[href_len - 1])) --href_len;
                        w.note_target[0] = 0;
                        w.note_ext = -1;
                        int ext = ext_note_lookup(&w, href, href_len);
                        if (ext >= 0) {
                            w.note_ext = ext;
                            w.note_open = true;
                        } else if (href_len > 1 && href[0] == '#') {
                            size_t dlen = decode_xml_entities_copy(href + 1, href_len - 1,
                                                                   w.note_target, sizeof(w.note_target));
                            if (dlen) w.note_open = true;
                        }
                        if (w.note_open) {
                            w.note_depth = w.depth;
                            w.note_marker = w.text.len;
                            w.note_image = -1;
                        }
                    }
                    const char* idv = NULL; size_t idlen = 0;
                    if (attr_value(html + at, html + end, "id", &idv, &idlen) ||
                        attr_value(html + at, html + end, "xml:id", &idv, &idlen) ||
                        attr_value(html + at, html + end, "name", &idv, &idlen)) {
                        char dec[HTML_NOTE_ID_CAP];
                        size_t dlen = decode_xml_entities_copy(idv, idlen, dec, sizeof(dec));
                        size_t id_pos = w.text.len + (!w.active && w.text.count ? 1 : 0);
                        (void)note_push_id(&w, dec, dlen, id_pos, SIZE_MAX, w.depth);
                    }
                }
                if (!closing && (name_equal(name, "img") || name_equal(name, "image") ||
                                 name_equal(name, "svg:image") || name_equal(name, "object"))) {
                    char path[HTML_IMAGE_PATH_MAX + 1];
                    if (image_attr(html + at, html + end, name_equal(name, "object"), path)) {
                        const bool inline_marker = w.note_open && w.note_image < 0;
                        err = inline_marker ? add_inline_image(&w, path) : add_image(&w, path);
                        if (err != ESP_OK) goto fail;
                    }
                    continue;
                }
                if (!closing && !self_closing && (name_equal(name, "head") || name_equal(name, "style") || name_equal(name, "script"))) {
                    memcpy(skip, name, sizeof(skip));
                } else if (block_tag(name)) {
                    bool line_break = name_equal(name, "br");
                    err = finish_block(&w, line_break);
                    if (err != ESP_OK) goto fail;
                    // br 仅换行；整段结束时才加段后距，不重复段前距和首行缩进。
                    // A br continues alignment and defers the trailing margin until paragraph end.
                    if (line_break)
                        w.current_style = (css_style_t){.mask = w.current_style.mask & (CSS_ALIGN | CSS_AFTER | CSS_SIZE | CSS_WEIGHT | CSS_AUTHORED | CSS_HEADING_LAYOUT | CSS_BREAK_AFTER),
                                                       .align = w.current_style.align, .after = w.current_style.after,
                                                       .size = w.current_style.size, .weight = w.current_style.weight,
                                                       .page_break = w.current_style.page_break & HTML_BREAK_AFTER};
                    else if (!closing && !self_closing) {
                        w.current_style = style_for(&w, name, html + at, html + end);
                        if (w.depth <= CSS_ANCESTOR_MAX) {
                            if (w.current_style.mask & CSS_LOCAL_ALIGN) {
                                w.align_at[w.depth] = w.current_style.align + 1;
                            } else if (w.align_at[w.depth]) {
                                w.current_style.align = w.align_at[w.depth] - 1;
                                w.current_style.mask |= CSS_ALIGN | CSS_AUTHORED | CSS_HEADING_LAYOUT;
                            }
                        }
                    }
                    else w.current_style = (css_style_t){0};
                    if (name[0] == 'h' && name[1] >= '1' && name[1] <= '3' && !name[2]) w.heading = !closing && !self_closing;
                    if (name[0] == 'h' && name[1] >= '1' && name[1] <= '6' && !name[2])
                        w.heading_level = !closing && !self_closing ? (uint8_t)(name[1] - '0') : 0;
                }
                if (!closing && !skip[0] && text_offset) {
                    const char *value = NULL; size_t length = 0;
                    bool matched = tag_offset == source_offset;
                    if (!matched && anchor && *anchor &&
                        (attr_value(html + at, html + end, "id", &value, &length) ||
                         attr_value(html + at, html + end, "xml:id", &value, &length) ||
                         attr_value(html + at, html + end, "name", &value, &length)) &&
                        length == strlen(anchor) && !memcmp(value, anchor, length)) matched = true;
                    if (matched) {
                        w.text.target_found = true;
                        *text_offset = w.text.len + (!w.active && w.text.count ? 1 : 0);
                    }
                }
                continue;
            }
        }
        if (skip[0]) { pos++; continue; }
        if (text_offset && source_offset != SIZE_MAX && !w.text.target_found && pos >= source_offset) {
            w.text.target_found = true;
            *text_offset = w.text.len + (!w.active && w.text.count ? 1 : 0);
        }
        uint32_t cp;
        size_t n = html[pos] == '&' ? entity(html + pos, len - pos, &cp) : 0;
        if (!n) n = utf8(html + pos, len - pos, &cp);
        if (!n) { err = ESP_ERR_INVALID_RESPONSE; goto fail; }
        err = emit(&w, cp);
        if (err != ESP_OK) goto fail;
        pos += n;
    }
    err = finish_block(&w, false);
    if (err == ESP_OK) err = reserve_text(&w, 0);
    if (err != ESP_OK) goto fail;
    w.text.utf8[w.text.len] = 0;
    if (w.note_ref_count) {
        html_note_t *notes = heap_caps_malloc(w.note_ref_count * sizeof(*notes), PSRAM_CAPS);
        if (notes) memset(notes, 0, w.note_ref_count * sizeof(*notes));
        if (notes) {
            size_t used = 0;
            for (size_t r = 0; r < w.note_ref_count; ++r) {
                // 跨文件脚注：解析器只记注号位置，文本在此复制进 owned_text。
                // Cross-file notes: the parser records the marker; copy the pre-extracted text here.
                if (w.note_refs[r].ext >= 0) {
                    const html_ext_note_t* ext = &w.ext_notes[w.note_refs[r].ext];
                    if (!ext->text || !ext->len) continue;
                    char* copy = heap_caps_malloc(ext->len + 1, PSRAM_CAPS);
                    if (!copy) break;
                    memcpy(copy, ext->text, ext->len);
                    copy[ext->len] = 0;
                    notes[used].marker_offset = w.note_refs[r].marker;
                    notes[used].marker_len = w.note_refs[r].marker_len;
                    if (w.note_refs[r].image < 0)
                        expand_note_marker_brackets(w.text.utf8, w.text.len,
                                                    &notes[used].marker_offset, &notes[used].marker_len);
                    notes[used].text_len = ext->len;
                    notes[used].image = w.note_refs[r].image;
                    notes[used].owned_text = copy;
                    ++used;
                    continue;
                }
                // 注释文本里指回注号的链接不是脚注引用；范围自包含的也跳过。
                // Back-links inside a note ("noteref") are not footnote refs, nor are self-containing ranges.
                if (!strncmp(w.note_refs[r].id, "noteref", 7)) continue;
                for (size_t i = 0; i < w.note_id_count; ++i) {
                    if (strcmp(w.note_refs[r].id, w.note_ids[i].id)) continue;
                    size_t start = w.note_ids[i].start, end = w.note_ids[i].end == SIZE_MAX ? w.text.len : w.note_ids[i].end;
                    // 空锚点 (<a id="n1"></a>) 或仅包住注号本身 (<a id="n1">[1]</a>) 时，延展到注释正文。
                    // Empty anchor or marker-only target (<a id="n1">[1]</a>): advance to the real note body text.
                    bool marker_only = end > start && note_is_short_badge(w.text.utf8 + start, end - start);
                    if ((end <= start || marker_only) && (marker_only ? end : start) < w.text.len) {
                        size_t scan = marker_only ? end : start;
                        while (scan < w.text.len && (w.text.utf8[scan] == ' ' || w.text.utf8[scan] == '\t' ||
                               w.text.utf8[scan] == '\r' || w.text.utf8[scan] == ':' ||
                               (scan + 3 <= w.text.len && !memcmp(w.text.utf8 + scan, "\xef\xbc\x9a", 3)))) {
                            scan += (w.text.utf8[scan] == '\xef') ? 3 : 1;
                        }
                        if (scan < w.text.len && w.text.utf8[scan] != '\n') {
                            size_t p = scan;
                            while (p < w.text.len && w.text.utf8[p] != '\n') ++p;
                            if (p > scan) { start = scan; end = p; }
                        } else if (scan < w.text.len) {
                            size_t next_line = scan;
                            while (next_line < w.text.len && (w.text.utf8[next_line] == '\n' || w.text.utf8[next_line] == ' ' ||
                                   w.text.utf8[next_line] == '\r' || w.text.utf8[next_line] == '\t')) ++next_line;
                            if (next_line < w.text.len) {
                                size_t p = next_line;
                                while (p < w.text.len && w.text.utf8[p] != '\n') ++p;
                                if (p > next_line && !note_is_short_badge(w.text.utf8 + next_line, p - next_line)) {
                                    start = next_line;
                                    end = p;
                                }
                            }
                        }
                    }
                    while (start < end && (w.text.utf8[start] == ' ' || w.text.utf8[start] == '\n' ||
                                           w.text.utf8[start] == '\r' || w.text.utf8[start] == '\t')) ++start;
                    while (end > start && (w.text.utf8[end - 1] == ' ' || w.text.utf8[end - 1] == '\n' ||
                                           w.text.utf8[end - 1] == '\r' || w.text.utf8[end - 1] == '\t')) --end;
                    if (end <= start) break;
                    if (w.note_refs[r].marker >= start && w.note_refs[r].marker < end) break;
                    if (end - start > HTML_NOTE_TEXT_MAX) break;
                    notes[used].marker_offset = w.note_refs[r].marker;
                    notes[used].marker_len = w.note_refs[r].marker_len;
                    if (w.note_refs[r].image < 0)
                        expand_note_marker_brackets(w.text.utf8, w.text.len,
                                                    &notes[used].marker_offset, &notes[used].marker_len);
                    notes[used].text_start = start;
                    notes[used].text_len = end - start;
                    notes[used].image = w.note_refs[r].image;
                    ++used;
                    break;
                }
            }
            if (used) { w.text.notes = notes; w.text.note_count = used; }
            else free(notes);
        }
    }
    *out = w.text;
    free(w.note_refs);
    free(w.note_ids);
    free(w.ancestors);
    free(w.rules);
    return ESP_OK;
fail:
    free(w.note_refs);
    free(w.note_ids);
    free(w.ancestors);
    free(w.rules);
    html_text_free(&w.text);
    return err;
}

esp_err_t html_to_blocks_with_css_target(const char* html, size_t len,
                                          const char* css, size_t css_len,
                                          const html_font_map_t* fonts,
                                          const char* anchor, size_t source_offset,
                                          size_t* text_offset, html_text_t* out) {
    return html_to_blocks_with_css_notes(html, len, css, css_len, fonts, anchor,
                                          source_offset, NULL, 0, text_offset, out);
}

esp_err_t html_to_blocks_with_css_anchor(const char* html, size_t len,
                                          const char* css, size_t css_len,
                                          const char* anchor, size_t* anchor_offset,
                                          html_text_t* out) {
    return html_to_blocks_with_css_target(html, len, css, css_len, NULL,
                                           anchor, SIZE_MAX, anchor_offset, out);
}

esp_err_t html_to_blocks_with_css(const char* html, size_t len,
                                   const char* css, size_t css_len, html_text_t* out) {
    return html_to_blocks_with_css_anchor(html, len, css, css_len, NULL, NULL, out);
}

esp_err_t html_to_blocks(const char* html, size_t len, html_text_t* out) {
    return html_to_blocks_with_css(html, len, NULL, 0, out);
}

/* ---- 跨文件脚注抽取 / Cross-file note text extraction ---- */

// 找到标签名起点与结束 '>'；返回 false 表示输入截断。返回标签名（小写，最多 15 字节）。
// Locate a tag's name and its closing '>'; false when the input ends first. The lowercased name
// is copied into `name` (at most 15 bytes).
static bool tag_bounds(const char* html, size_t len, size_t pos, bool* closing,
                       size_t* name_start, size_t* end, char* name, size_t name_cap) {
    if (pos >= len || html[pos] != '<') return false;
    size_t at = pos + 1;
    *closing = at < len && html[at] == '/';
    if (*closing) ++at;
    size_t start = at;
    while (at < len && name_char((unsigned char)html[at])) ++at;
    size_t name_len = at - start;
    if (!name_len || name_len >= name_cap) return false;
    for (size_t i = 0; i < name_len; ++i) name[i] = (char)lower((unsigned char)html[start + i]);
    name[name_len] = 0;
    char quote = 0;
    size_t scan = at;
    for (; scan < len; ++scan) {
        char c = html[scan];
        if (quote) { if (c == quote) quote = 0; }
        else if (c == '\'' || c == '"') quote = c;
        else if (c == '>') break;
    }
    if (scan >= len) return false;
    *name_start = start;
    *end = scan;
    return true;
}

// 跳过整个元素（含嵌套同名标签），返回结束 '>' 之后的偏移。
// Skip a whole element including nested same-name tags; return the offset after its end.
static size_t skip_element(const char* html, size_t len, size_t pos, const char* name) {
    bool closing;
    size_t name_start = 0, end = 0;
    char tag[16];
    if (!tag_bounds(html, len, pos, &closing, &name_start, &end, tag, sizeof(tag))) return len;
    (void)name_start;
    if (closing || strcmp(tag, name)) return end + 1;
    if (end > pos && html[end - 1] == '/') return end + 1;
    size_t depth = 1;
    size_t scan = end + 1;
    while (scan < len) {
        if (html[scan] == '<') {
            bool cl;
            size_t ns, e;
            char t[16];
            if (!tag_bounds(html, len, scan, &cl, &ns, &e, t, sizeof(t))) break;
            (void)ns;
            if (!strcmp(t, name)) {
                if (cl) {
                    if (--depth == 0) return e + 1;
                } else if (!(e > scan && html[e - 1] == '/')) {
                    ++depth;
                }
            }
            scan = e + 1;
            continue;
        }
        ++scan;
    }
    return len;
}

static bool note_extract_block_stop(const char* t) {
    return block_tag(t) || !strcmp(t, "dd") || !strcmp(t, "dt") ||
           !strcmp(t, "aside") || !strcmp(t, "section");
}

static char* note_extract_range_text(const char* html, size_t scan_start, size_t content_end, size_t* text_len) {
    char* out = heap_caps_malloc(HTML_NOTE_TEXT_MAX + 1, PSRAM_CAPS);
    if (!out) return NULL;
    size_t used = 0;
    bool pending_space = false;
    for (size_t p = scan_start; p < content_end;) {
        if (html[p] == '<') {
            bool cl;
            size_t ns = 0, e = 0;
            char t[16];
            if (!tag_bounds(html, content_end, p, &cl, &ns, &e, t, sizeof(t))) break;
            (void)ns;
            if (!cl && (!strcmp(t, "script") || !strcmp(t, "style"))) {
                p = skip_element(html, content_end, p, t);
                continue;
            }
            if (!cl && !strcmp(t, "a")) {
                size_t ne = ns;
                while (ne < e && name_char((unsigned char)html[ne])) ++ne;
                const char* ah = NULL;
                size_t ah_len = 0;
                if (note_is_backlink_attr(html + ne, html + e) ||
                    (attr_value(html + ne, html + e, "href", &ah, &ah_len) && ah_len && memchr(ah, '#', ah_len))) {
                    p = skip_element(html, content_end, p, t);
                    continue;
                }
            }
            p = e + 1;
            continue;
        }
        uint32_t cp = 0;
        size_t n = html[p] == '&' ? entity(html + p, content_end - p, &cp) : 0;
        if (!n) n = utf8(html + p, content_end - p, &cp);
        if (!n) { ++p; continue; }
        p += n;
        if (cp == 0xa0 || (cp < 128 && ascii_space((unsigned char)cp))) {
            if (used) pending_space = true;
            continue;
        }
        if (cp == 0x200b || cp == 0x200c || cp == 0x200d || cp == 0x2060 || cp == 0xfeff) continue;
        char bytes[4];
        size_t bytes_len;
        if (cp < 0x80) { bytes[0] = (char)cp; bytes_len = 1; }
        else if (cp < 0x800) {
            bytes[0] = (char)(0xc0 | (cp >> 6)); bytes[1] = (char)(0x80 | (cp & 63)); bytes_len = 2;
        } else if (cp < 0x10000) {
            bytes[0] = (char)(0xe0 | (cp >> 12)); bytes[1] = (char)(0x80 | ((cp >> 6) & 63));
            bytes[2] = (char)(0x80 | (cp & 63)); bytes_len = 3;
        } else {
            bytes[0] = (char)(0xf0 | (cp >> 18)); bytes[1] = (char)(0x80 | ((cp >> 12) & 63));
            bytes[2] = (char)(0x80 | ((cp >> 6) & 63)); bytes[3] = (char)(0x80 | (cp & 63));
            bytes_len = 4;
        }
        if (used + bytes_len + 1 > HTML_NOTE_TEXT_MAX) break;
        if (pending_space && used) out[used++] = ' ';
        pending_space = false;
        memcpy(out + used, bytes, bytes_len);
        used += bytes_len;
    }
    while (used && out[used - 1] == ' ') --used;
    out[used] = 0;
    if (!used) { free(out); return NULL; }
    if (text_len) *text_len = used;
    return out;
}

static char* note_extract_following_block(const char* html, size_t limit, size_t after, size_t* text_len) {
    size_t stop = limit, scan = after;
    while (scan < limit) {
        if (html[scan] != '<') { ++scan; continue; }
        bool cl;
        size_t ns = 0, e = 0;
        char t[16];
        if (!tag_bounds(html, limit, scan, &cl, &ns, &e, t, sizeof(t))) break;
        (void)ns;
        if (note_extract_block_stop(t)) { stop = scan; break; }
        scan = e + 1;
    }
    if (stop > after) {
        size_t slen = 0;
        char* s = note_extract_range_text(html, after, stop, &slen);
        if (s) {
            size_t skip = 0;
            while (skip < slen && (s[skip] == ' ' || s[skip] == ':' || s[skip] == '.' ||
                   (skip + 3 <= slen && !memcmp(s + skip, "\xef\xbc\x9a", 3)))) {
                skip += (s[skip] == '\xef') ? 3 : 1;
            }
            if (skip < slen && !note_is_short_badge(s + skip, slen - skip)) {
                if (skip) { memmove(s, s + skip, slen - skip + 1); slen -= skip; }
                if (text_len) *text_len = slen;
                return s;
            }
            free(s);
        }
    }
    size_t next_open = SIZE_MAX, next_end = limit;
    scan = stop;
    while (scan < limit) {
        if (html[scan] != '<') { ++scan; continue; }
        bool cl;
        size_t ns = 0, e = 0;
        char t[16];
        if (!tag_bounds(html, limit, scan, &cl, &ns, &e, t, sizeof(t))) break;
        (void)ns;
        if (!cl && (!strcmp(t, "p") || !strcmp(t, "dd") || !strcmp(t, "div") || !strcmp(t, "li"))) {
            next_open = e + 1;
            size_t s2 = next_open;
            while (s2 < limit) {
                if (html[s2] != '<') { ++s2; continue; }
                bool cl2;
                size_t ns2 = 0, e2 = 0;
                char t2[16];
                if (!tag_bounds(html, limit, s2, &cl2, &ns2, &e2, t2, sizeof(t2))) break;
                (void)ns2;
                if (note_extract_block_stop(t2)) { next_end = s2; break; }
                s2 = e2 + 1;
            }
            break;
        }
        if (cl && (!strcmp(t, "aside") || !strcmp(t, "section") || !strcmp(t, "body"))) break;
        scan = e + 1;
    }
    if (next_open != SIZE_MAX && next_end > next_open) {
        size_t slen = 0;
        char* s = note_extract_range_text(html, next_open, next_end, &slen);
        if (s && !note_is_short_badge(s, slen)) {
            if (text_len) *text_len = slen;
            return s;
        }
        free(s);
    }
    return NULL;
}

static char* html_extract_id_text_body(const char* html, size_t len, size_t tag_start, size_t tag_end,
                                       const char* tag, size_t* text_len) {
    bool empty_anchor = (tag_end > tag_start && html[tag_end - 1] == '/');
    const size_t window = 32768;
    size_t limit = len - tag_end - 1 < window ? len : tag_end + 1 + window;
    size_t scan_start = tag_end + 1, content_end = limit, after_close = limit;
    if (!empty_anchor) {
        size_t depth = 1, scan = scan_start;
        while (scan < limit) {
            if (html[scan] != '<') { ++scan; continue; }
            bool cl;
            size_t ns = 0, e = 0;
            char t[16];
            if (!tag_bounds(html, limit, scan, &cl, &ns, &e, t, sizeof(t))) break;
            (void)ns;
            if (!strcmp(t, tag)) {
                if (cl) {
                    if (--depth == 0) { content_end = scan; after_close = e + 1; break; }
                } else if (!(e > scan && html[e - 1] == '/')) {
                    ++depth;
                }
            }
            scan = e + 1;
        }
        if (scan_start == content_end && (!strcmp(tag, "a") || !strcmp(tag, "span"))) {
            empty_anchor = true;
            scan_start = after_close;
        }
    } else {
        after_close = tag_end + 1;
    }
    if (empty_anchor) {
        if (!strcmp(tag, "a") || !strcmp(tag, "span")) {
            return note_extract_following_block(html, limit, scan_start, text_len);
        }
        return NULL;
    }
    size_t used = 0;
    char* out = note_extract_range_text(html, scan_start, content_end, &used);
    // 若 id 元素里只有注号本身（如 <a id="n39">[39]</a> 正文 / <p id="n39">[39]</p><p>正文</p>），继续取紧随正文。
    if (!out || note_is_short_badge(out, used)) {
        size_t flen = 0;
        char* follow = after_close < limit ? note_extract_following_block(html, limit, after_close, &flen) : NULL;
        if (follow) {
            free(out);
            if (text_len) *text_len = flen;
            return follow;
        }
    }
    if (!out) return NULL;
    if (text_len) *text_len = used;
    return out;
}

char* html_extract_id_text(const char* html, size_t len, const char* id, size_t* text_len) {
    if (text_len) *text_len = 0;
    if (!html || !id || !id[0]) return NULL;
    size_t id_len = strlen(id);
    if (id_len > 64) return NULL;
    for (size_t i = 0; i < id_len; ++i) {
        unsigned char c = (unsigned char)id[i];
        if (c <= ' ' || c == '"' || c == '\'' || c == '<' || c == '>' || c == '&') return NULL;
    }
    size_t pos = 0, tag_start = SIZE_MAX, tag_end = 0;
    while (pos < len) {
        if (html[pos] != '<' || (pos + 1 < len && (html[pos + 1] == '!' || html[pos + 1] == '?'))) {
            ++pos;
            continue;
        }
        bool closing;
        size_t name_start = 0, end = 0;
        char tag[16];
        if (!tag_bounds(html, len, pos, &closing, &name_start, &end, tag, sizeof(tag))) break;
        if (!closing) {
            const char* value = NULL;
            size_t value_len = 0;
            size_t name_end = name_start;
            while (name_end < end && name_char((unsigned char)html[name_end])) ++name_end;
            const char* attrs = html + name_end;
            if ((attr_value(attrs, html + end, "id", &value, &value_len) ||
                 attr_value(attrs, html + end, "xml:id", &value, &value_len) ||
                 attr_value(attrs, html + end, "name", &value, &value_len)) &&
                value_len == id_len && !memcmp(value, id, id_len)) {
                tag_start = pos;
                tag_end = end;
                break;
            }
        }
        pos = end + 1;
    }
    if (tag_start == SIZE_MAX) return NULL;
    bool closing;
    size_t name_start = 0;
    char tag[16];
    if (!tag_bounds(html, len, tag_start, &closing, &name_start, &tag_end, tag, sizeof(tag))) return NULL;
    (void)name_start;
    return html_extract_id_text_body(html, len, tag_start, tag_end, tag, text_len);
}
