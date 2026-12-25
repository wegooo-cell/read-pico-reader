/* SPDX-License-Identifier: Apache-2.0
 * 中文：四套排版预设（均衡书卷 / 紧凑速读 / 稀疏舒朗 / 大字省力）的名称与预览示意图。
 *       所有预设保持默认背景，统一使用默认左竖线题头（竖排模式保持原竖排题头）。
 * English: Names and preview swatches for the four layout presets.
 *          All presets preserve the paper background and use the default vertical-bar heading.
 */
#if defined(ESP_PLATFORM) && !KIIKO_BOARD_METALIO47 && defined(__GNUC__) && !defined(__clang__)
#pragma GCC push_options
#pragma GCC optimize("Os")
#endif

static const char *const k_book_theme_names[APP_BOOK_THEME_COUNT] = {
    "均衡书卷", "紧凑速读", "稀疏舒朗", "大字省力"
};

// 预设面板里的微型示意图（统一默认竖线题头，直观区分四套正文密度与边距）
static void theme_draw_swatch(uint8_t *fb, EpdRect box, app_book_theme_t theme) {
    ui_fill_round_rect(fb, box, 12, UI_GRAY_WHITE);
    ui_draw_round_rect(fb, box, 12, 0xc0);
    int inset = 13, step = 11, line_h = 2;
    if (theme == APP_BOOK_THEME_GRIDNOTE) {
        // 紧凑速读：窄边距、紧凑行距
        inset = 9; step = 7; line_h = 2;
    } else if (theme == APP_BOOK_THEME_JOURNAL) {
        // 稀疏舒朗：宽边距、大行距
        inset = 18; step = 16; line_h = 2;
    } else if (theme == APP_BOOK_THEME_MODERNIST) {
        // 大字省力：较宽笔画、疏朗大字
        inset = 11; step = 14; line_h = 4;
    }
    // 统一默认左竖线题头
    ui_fill_rect_fast((EpdRect){box.x + inset, box.y + 14, 3, 24}, UI_GRAY_BLACK, fb);
    ui_fill_rect_fast((EpdRect){box.x + inset + 8, box.y + 16, 22, 4}, 0x48, fb);
    ui_fill_rect_fast((EpdRect){box.x + inset + 8, box.y + 27, 40, 6}, 0x10, fb);
    for (int y = box.y + 50; y < box.y + box.height - 10; y += step)
        ui_fill_rect_fast((EpdRect){box.x + inset, y, box.width - 2 * inset, line_h},
                          line_h > 2 ? 0x70 : 0x80, fb);
}

#if defined(ESP_PLATFORM) && !KIIKO_BOARD_METALIO47 && defined(__GNUC__) && !defined(__clang__)
#pragma GCC pop_options
#endif
