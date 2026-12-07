/* SPDX-License-Identifier: Apache-2.0 */

typedef enum {
    DOT_SUN, DOT_PARTLY_CLOUDY, DOT_OVERCAST, DOT_SNOW, DOT_LIGHT_RAIN, DOT_RAIN, DOT_HEAVY_RAIN,
    DOT_SLEET, DOT_THUNDER, DOT_FOG, DOT_HAZE, DOT_ICE, DOT_DUST, DOT_SANDSTORM, DOT_UNKNOWN,
} dot_weather_icon_t;

static dot_weather_icon_t home_dot_weather_icon(const char *condition) {
    if (strstr(condition, "雷")) return DOT_THUNDER;
    if (strstr(condition, "冰雹") || strstr(condition, "冻雨") || strstr(condition, "冰粒")) return DOT_ICE;
    if (strstr(condition, "雨夹雪") || strstr(condition, "雨雪")) return DOT_SLEET;
    if (strstr(condition, "雪")) return DOT_SNOW;
    if (strstr(condition, "大雨") || strstr(condition, "暴雨")) return DOT_HEAVY_RAIN;
    if (strstr(condition, "中雨")) return DOT_RAIN;
    if (strstr(condition, "雨")) return DOT_LIGHT_RAIN;
    if (strstr(condition, "沙尘暴")) return DOT_SANDSTORM;
    if (strstr(condition, "尘") || strstr(condition, "沙")) return DOT_DUST;
    if (strstr(condition, "霾")) return DOT_HAZE;
    if (strstr(condition, "雾")) return DOT_FOG;
    if (strstr(condition, "云")) return DOT_PARTLY_CLOUDY;
    if (strstr(condition, "阴")) return DOT_OVERCAST;
    if (strstr(condition, "晴")) return DOT_SUN;
    return DOT_UNKNOWN;
}

// 图标使用方形点阵。晴天核心和光芒在横纵方向等径。/ Use a square icon grid with equal sun diameters and rays.
enum { ROUND_WEATHER_ICON_SIZE = 10 };
enum { ROUND_WEATHER_TEMP_H = 6, ROUND_WEATHER_TEMP_Y = 11 };

static const char round_weather_icons[][ROUND_WEATHER_ICON_SIZE][ROUND_WEATHER_ICON_SIZE + 1] = {
    [DOT_SUN] = {
        "....##....", ".#......#.", "....##....", "...####...", "#.######.#",
        "#.######.#", "...####...", "....##....", ".#......#.", "....##....",
    },
    [DOT_PARTLY_CLOUDY] = {
        "...#......", ".#...#....", "..###.....", "#.###.....", "...##.##..",
        ".....####.", "...##.####", "..########", "..#######.", "..........",
    },
    [DOT_OVERCAST] = {
        "..........", ".....##...", "....####..", "..##.####.", ".#########",
        "##########", "##########", ".########.", "..######..", "..........",
    },
    [DOT_SNOW] = {
        "....##....", ".#..##..#.", "..#.##.#..", "...####...", "##########",
        "##########", "...####...", "..#.##.#..", ".#..##..#.", "....##....",
    },
    [DOT_LIGHT_RAIN] = {
        ".....##...", "....####..", "..##.####.", ".#########", "##########",
        ".########.", "..........", "...#...#..", "..#...#...", "..........",
    },
    [DOT_RAIN] = {
        ".....##...", "....####..", "..##.####.", ".#########", "##########",
        ".########.", "..........", "...#..#..#", "..#..#..#.", ".#..#..#..",
    },
    [DOT_HEAVY_RAIN] = {
        ".....##...", "....####..", "..##.####.", ".#########", "##########",
        ".########.", "...#..#..#", "..#..#..#.", ".#..#..#..", "#..#..#...",
    },
    [DOT_SLEET] = {
        ".....##...", "....####..", "..##.####.", ".#########", "##########",
        ".########.", "...#...#..", "..#...###.", ".#.....#..", "..........",
    },
    [DOT_THUNDER] = {
        ".....##...", "....####..", "..##.####.", ".#########", "##########",
        ".########.", ".....##...", "....####..", ".....#....", "....#.....",
    },
    [DOT_FOG] = {
        "..........", "...#####..", "..........", ".########.",
        "..........", "..#######.", "..........", ".########.", "..........", "..........",
    },
    [DOT_HAZE] = {
        "..........", "..#.#.#...", "...#.#.#..", "..........", ".#.#.#.#..",
        "..#.#.#.#.", "..........", "..#.#.#...", "...#.#.#..", "..........",
    },
    [DOT_ICE] = {
        "....#.....", "...#.#....", "....#...#.", ".......#.#", "...#....#.",
        "..#.#.....", "...#..#...", ".....#.#..", "......#...", "..........",
    },
    [DOT_DUST] = {
        "..........", "...#......", ".......#..", "..#.....#.", ".....##...",
        "........#.", ".###......", "....####..", "..........", "..........",
    },
    [DOT_SANDSTORM] = {
        ".....##...", "...##..##.", ".......##.", ".#####....", "......###.",
        "##........", ".#######..", "........#.", "...#####..", "..........",
    },
    [DOT_UNKNOWN] = {
        "..........", "...####...", "..#....#..", ".......#..", ".....##...",
        "....#.....", "....#.....", "..........", "....#.....", "..........",
    },
};

static const uint8_t round_weather_digits[10][ROUND_WEATHER_TEMP_H] = {
    {6, 9, 9, 9, 9, 6}, {2, 6, 2, 2, 2, 7}, {6, 9, 1, 2, 4, 15},
    {14, 1, 6, 1, 9, 6}, {2, 6, 10, 15, 2, 2}, {15, 8, 14, 1, 9, 6},
    {6, 8, 14, 9, 9, 6}, {15, 1, 2, 2, 4, 4}, {6, 9, 6, 9, 9, 6},
    {6, 9, 9, 7, 1, 6},
};

static const uint8_t round_weather_narrow[10][ROUND_WEATHER_TEMP_H] = {
    {2, 5, 5, 5, 5, 2}, {2, 6, 2, 2, 2, 7}, {6, 1, 1, 2, 4, 7},
    {6, 1, 2, 1, 1, 6}, {1, 3, 5, 7, 1, 1}, {7, 4, 6, 1, 1, 6},
    {3, 4, 6, 5, 5, 2}, {7, 1, 2, 2, 4, 4}, {2, 5, 2, 5, 5, 2},
    {2, 5, 5, 3, 1, 6},
};

static bool round_weather_cell(int row, int col) {
    const int dx = 2 * col - HOME_DOT_GRID + 1;
    const int dy = 2 * row - HOME_DOT_GRID + 1;
    return dx * dx + dy * dy <= HOME_DOT_GRID * HOME_DOT_GRID;
}

static void round_weather_temperature(uint32_t result[ROUND_WEATHER_TEMP_H], bool valid, int degrees) {
    static const uint8_t degree[] = {2, 5, 2};
    char number[12];
    const int written = snprintf(number, sizeof(number), "%d", degrees);
    const bool negative = number[0] == '-';
    const int count = written - negative;
    if (!valid || count < 1 || count > 3) {
        result[2] = 0x1bu << (HOME_DOT_GRID / 2 - 2);
        return;
    }
    const int digit_width = count == 3 ? 3 : 4;
    const int sign_width = negative ? 3 : 0;
    const int width = sign_width + count * digit_width + count + 3;
    const int extra_space = width & 1;
    const int pad = (HOME_DOT_GRID - width - extra_space) / 2;
    const uint8_t (*glyphs)[ROUND_WEATHER_TEMP_H] =
        digit_width == 4 ? round_weather_digits : round_weather_narrow;
    for (int row = 0; row < ROUND_WEATHER_TEMP_H; ++row) {
        uint32_t line = negative && row == 3 ? 6u : 0u;
        for (int index = 0; index < count; ++index) {
            if (index) line <<= 1;
            line = (line << digit_width) | glyphs[number[index + negative] - '0'][row];
        }
        line = (line << (4 + extra_space)) | (row < 3 ? degree[row] : 0u);
        result[row] = line << pad;
    }
}

static void draw_home_dot_weather_base(uint8_t *fb, EpdRect square) {
    ui_fill_round_rect_aa(fb, square, square.width / 2, ui_main_module_gray());
}

static void draw_home_weather_dots(uint8_t *fb, EpdRect square, const char *condition, int degrees) {
    const int pitch = home_dot_square_pitch(square);
    if (pitch < 3) return;
    const int first_x = square.x + (square.width - (HOME_DOT_GRID - 1) * pitch) / 2;
    const int first_y = square.y + (square.height - (HOME_DOT_GRID - 1) * pitch) / 2;
    const int icon_x = (HOME_DOT_GRID - ROUND_WEATHER_ICON_SIZE) / 2;
    const dot_weather_icon_t icon = condition ? home_dot_weather_icon(condition) : DOT_UNKNOWN;
    uint32_t temperature[ROUND_WEATHER_TEMP_H] = {0};
    round_weather_temperature(temperature, condition != NULL, degrees);
    for (int row = 0; row < HOME_DOT_GRID; ++row) {
        for (int col = 0; col < HOME_DOT_GRID; ++col) {
            if (!round_weather_cell(row, col)) continue;
            bool on = false;
            if (row < ROUND_WEATHER_ICON_SIZE && col >= icon_x && col < icon_x + ROUND_WEATHER_ICON_SIZE) {
                on = round_weather_icons[icon][row][col - icon_x] == '#';
            } else if (row >= ROUND_WEATHER_TEMP_Y && row < ROUND_WEATHER_TEMP_Y + ROUND_WEATHER_TEMP_H) {
                on = (temperature[row - ROUND_WEATHER_TEMP_Y] >> (HOME_DOT_GRID - col - 1)) & 1u;
            }
            epd_fill_circle(first_x + col * pitch, first_y + row * pitch, pitch / 3,
                            on ? UI_GRAY_BLACK : 0xc0, fb);
        }
    }
}

static void draw_home_dot_weather(uint8_t *fb, EpdRect card, bool background) {
    const EpdRect square = home_widget_dot_square(card);
    if (background) draw_home_dot_weather_base(fb, square);
    const bool valid = s_weather.valid && s_weather.revision == app_settings_home_weather_revision();
    draw_home_weather_dots(fb, square, valid ? s_weather.condition : NULL, s_weather.temperature);
}
