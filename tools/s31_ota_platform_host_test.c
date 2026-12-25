/* SPDX-License-Identifier: Apache-2.0
 * 中文：S31 自建 OTA 平台 /firmware/latest 的有界解析、来源固定及 publishedAt 排序回归。
 * English: Host regression for S31 self-hosted OTA /firmware/latest bounds, origin pinning and publishedAt ordering.
 */
#include "ota_online.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if !KIIKO_BOARD_METALIO47 || KIIKO_BOARD_METALIO47 != 1
#error "Compile this S31 platform test with KIIKO_BOARD_METALIO47=1"
#endif

#define TEST_ID "r_bOZgtQhOUw77bNjj"
#define TEST_SHA "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef"
#define TEST_SHA_UPPER "0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF"
#define TEST_URL S31_OTA_PLATFORM_ORIGIN "/firmware/files/" TEST_ID "/app"
static const char *fixture =
    "{\"releaseId\":\"" TEST_ID "\",\"version\":\"0.5.0-beta.13\",\"publishedAt\":\"20261223204530\","
    "\"publishedAtIso\":\"2026-12-23T12:45:30.000Z\",\"notes\":\"S31 platform OTA test\",\"future\":{\"x\":1},"
    "\"urls\":{\"segmented\":\"" S31_OTA_PLATFORM_ORIGIN "/firmware/files/" TEST_ID "/segmented\","
    "\"merged\":\"" S31_OTA_PLATFORM_ORIGIN "/firmware/files/" TEST_ID "/merged\",\"app\":\"" TEST_URL "\"},"
    "\"files\":{\"segmented\":{\"filename\":\"0.5.0-beta.13-segmented.zip\",\"files\":[{\"name\":\"bootloader.bin\",\"offset\":\"0x2000\",\"size\":1024,\"sha256\":\"%s\"}]},"
    "\"merged\":{\"filename\":\"0.5.0-beta.13-merged.bin\",\"size\":4096,\"sha256\":\"%s\"},"
    "\"app\":{\"filename\":\"0.5.0-beta.13-app.bin\",\"size\":%s,\"sha256\":\"%s\"}}}";

static void replace_once(char *buffer, size_t capacity, const char *from, const char *to) {
    char *at = strstr(buffer, from);
    assert(at);
    const size_t tail = strlen(at + strlen(from)) + 1;
    const size_t offset = (size_t)(at - buffer);
    assert(offset + strlen(to) + tail <= capacity);
    memmove(at + strlen(to), at + strlen(from), tail);
    memcpy(at, to, strlen(to));
}
static size_t make_fixture(char *buffer, size_t capacity, const char *size, const char *sha) {
    const int written = snprintf(buffer, capacity, fixture, TEST_SHA, TEST_SHA, size, sha);
    assert(written > 0 && (size_t)written < capacity);
    return (size_t)written;
}

int main(void) {
    char buffer[8192], mutation[8192];
    pico_release_t release;
    size_t length = make_fixture(buffer, sizeof(buffer), "5462032", TEST_SHA);
    assert(pico_release_parse_platform(buffer, length, &release) == ESP_OK);
    assert(!strcmp(release.version, "0.5.0-beta.13"));
    assert(!strcmp(release.published_at, "20261223204530"));
    assert(!strcmp(release.url, TEST_URL));
    assert(!strcmp(release.sha256, TEST_SHA));
    assert(release.size == 5462032);
    assert(!strcmp(release.notes, "S31 platform OTA test"));
    assert(!strcmp(release.project, PICO_OTA_PROJECT) && !strcmp(release.board, PICO_OTA_BOARD));
    assert(!strcmp(release.layout, PICO_OTA_LAYOUT) && !strcmp(release.minimum_base_version, S31_OTA_PLATFORM_MIN_BASE));
    // 大写十六进制随后由下载校验按不区分大小写比较。/ Uppercase hexadecimal is accepted for the later case-insensitive hash check.
    length = make_fixture(buffer, sizeof(buffer), "5462032", TEST_SHA_UPPER);
    assert(pico_release_parse_platform(buffer, length, &release) == ESP_OK && !strcmp(release.sha256, TEST_SHA_UPPER));
    // 平台按 14 位 publishedAt 排序，回滚重发旧版本会得到更大的时间戳。/ Ordering uses the 14-digit stamp, so rollback reposts also compare newer.
    length = make_fixture(buffer, sizeof(buffer), "5462032", TEST_SHA);
    assert(pico_platform_update_newer("20261223204530", NULL));
    assert(pico_platform_update_newer("20261223204530", ""));
    assert(pico_platform_update_newer("20261223204530", "not-a-stamp"));
    assert(pico_platform_update_newer("20261223204530", "20261223204529"));
    assert(!pico_platform_update_newer("20261223204530", "20261223204530"));
    assert(!pico_platform_update_newer("20261223204530", "20261223204531"));
    assert(!pico_platform_update_newer("2026122320453", "20261223204529"));
    assert(!pico_platform_update_newer("2026122320453x", "20261223204529"));
    assert(pico_platform_update_newer("20261224000000", "20261223204530"));
    // 有界长度与空白载荷。/ Bounded length and surrounding whitespace.
    assert(pico_release_parse_platform(NULL, length, &release) == ESP_ERR_INVALID_ARG);
    assert(pico_release_parse_platform(buffer, 0, &release) == ESP_ERR_INVALID_ARG);
    assert(pico_release_parse_platform(buffer, S31_OTA_PLATFORM_FEED_MAX + 1, &release) == ESP_ERR_INVALID_ARG);
    strcpy(mutation, buffer);
    strcat(mutation, " \r\n\t");
    assert(pico_release_parse_platform(mutation, strlen(mutation), &release) == ESP_OK);
    memcpy(mutation, buffer, length + 1);
    mutation[10] = 0;
    assert(pico_release_parse_platform(mutation, length, &release) == ESP_ERR_INVALID_ARG);
    // 来源固定：错误协议、端口、域名、路径、查询参数与 releaseId 不匹配均拒绝。/ Pin the origin and app URL; reject any substitution.
    const char *bad_urls[] = {
        "\"https://wall.smn.icu:52166/firmware/files/" TEST_ID "/app\"",
        "\"http://wall.smn.icu:52167/firmware/files/" TEST_ID "/app\"",
        "\"http://wall.smn.icu.evil:52166/firmware/files/" TEST_ID "/app\"",
        "\"http://wall.smn.icu:52166/firmware/files/" TEST_ID "/app?x=1\"",
        "\"http://wall.smn.icu:52166/firmware/files/" TEST_ID "/merged\"",
        "\"http://wall.smn.icu:52166/firmware/files/r_other/app\"",
        "\"http://wall.smn.icu:52166/firmware/files/r_bad/id/app\"",
        "\"http://wall.smn.icu:52166/firmware/files/" TEST_ID "/app/\"",
        "\"http://user@wall.smn.icu:52166/firmware/files/" TEST_ID "/app\"",
        "\"http://wall.smn.icu:52166/firmware/files/" TEST_ID "/app/../app\"", "\"\"", "null",
    };
    for (size_t i = 0; i < sizeof(bad_urls) / sizeof(bad_urls[0]); ++i) {
        strcpy(mutation, buffer);
        replace_once(mutation, sizeof(mutation), "\"" TEST_URL "\"", bad_urls[i]);
        assert(pico_release_parse_platform(mutation, strlen(mutation), &release) != ESP_OK);
        assert(release.version[0] == 0 && release.size == 0);
    }
    // releaseId 与校验值边界。/ releaseId and digest bounds.
    strcpy(mutation, buffer);
    replace_once(mutation, sizeof(mutation), "\"releaseId\":\"" TEST_ID "\"", "\"releaseId\":\"r_bOZgt/bOUw77bNjj\"");
    assert(pico_release_parse_platform(mutation, strlen(mutation), &release) != ESP_OK);
    strcpy(mutation, buffer);
    replace_once(mutation, sizeof(mutation), "\"releaseId\":\"" TEST_ID "\"", "\"releaseId\":\"r_bOZgtQhOUw77bNjj-extra-extra-extra-extra-extra-extra-extra-extra\"");
    assert(pico_release_parse_platform(mutation, strlen(mutation), &release) != ESP_OK);
    length = make_fixture(buffer, sizeof(buffer), "5462032", "g123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef");
    assert(pico_release_parse_platform(buffer, length, &release) != ESP_OK);
    length = make_fixture(buffer, sizeof(buffer), "5462032", "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcde");
    assert(pico_release_parse_platform(buffer, length, &release) != ESP_OK);
    length = make_fixture(buffer, sizeof(buffer), "5462032", TEST_SHA);
    // 大小必须为单应用槽内的整数。/ Size must be an integral image fitting the one application slot.
    const char *good_sizes[] = {"288", "5462032", "7733248"};
    for (size_t i = 0; i < 3; ++i) {
        length = make_fixture(buffer, sizeof(buffer), good_sizes[i], TEST_SHA);
        assert(pico_release_parse_platform(buffer, length, &release) == ESP_OK);
        assert(release.size == (uint32_t)strtoul(good_sizes[i], NULL, 10));
    }
    const char *bad_sizes[] = {"0", "287", "7733249", "4096.5", "\"4096\"", "null", "1e10", "-4096"};
    for (size_t i = 0; i < sizeof(bad_sizes) / sizeof(bad_sizes[0]); ++i) {
        length = make_fixture(buffer, sizeof(buffer), bad_sizes[i], TEST_SHA);
        assert(pico_release_parse_platform(buffer, length, &release) != ESP_OK);
    }
    length = make_fixture(buffer, sizeof(buffer), "5462032", TEST_SHA);
    // 版本与发布时间格式。/ Version and publication stamp syntax.
    const char *bad_versions[] = {"", "-0.5.0", "0.5.0 beta.13", "0.5.0/../../x", "0123456789012345678901234567890123"};
    for (size_t i = 0; i < sizeof(bad_versions) / sizeof(bad_versions[0]); ++i) {
        char needle[256];
        snprintf(needle, sizeof(needle), "\"version\":\"0.5.0-beta.13\"");
        strcpy(mutation, buffer);
        size_t at = (size_t)(strstr(mutation, needle) - mutation);
        snprintf(mutation, sizeof(mutation), "%.*s\"version\":\"%s\"%s", (int)at, buffer, bad_versions[i], strstr(buffer, needle) + strlen(needle));
        assert(pico_release_parse_platform(mutation, strlen(mutation), &release) != ESP_OK);
    }
    const char *bad_stamps[] = {"\"publishedAt\":20261223204530", "\"publishedAt\":\"2026122320453\"", "\"publishedAt\":\"2026122320453x\"", "\"publishedAt\":\"202612232045300\"", "\"publishedAt\":null", "\"publishedAt\":\"\""};
    for (size_t i = 0; i < sizeof(bad_stamps) / sizeof(bad_stamps[0]); ++i) {
        strcpy(mutation, buffer);
        replace_once(mutation, sizeof(mutation), "\"publishedAt\":\"20261223204530\"", bad_stamps[i]);
        assert(pico_release_parse_platform(mutation, strlen(mutation), &release) != ESP_OK);
    }
    // 必填对象、重复键及尾随载荷。/ Required objects, duplicate keys and trailing payloads.
    strcpy(mutation, buffer); replace_once(mutation, sizeof(mutation), "\"urls\":", "\"urlz\":");
    assert(pico_release_parse_platform(mutation, strlen(mutation), &release) != ESP_OK);
    strcpy(mutation, buffer); replace_once(mutation, sizeof(mutation), "\"app\":{", "\"apz\":{");
    assert(pico_release_parse_platform(mutation, strlen(mutation), &release) != ESP_OK);
    strcpy(mutation, buffer); replace_once(mutation, sizeof(mutation), "\"notes\":\"S31 platform OTA test\",", "");
    assert(pico_release_parse_platform(mutation, strlen(mutation), &release) != ESP_OK);
    strcpy(mutation, buffer); replace_once(mutation, sizeof(mutation), "\"app\":{\"filename\"", "\"app\":{\"filename\":\"other.bin\",\"filename\"");
    assert(pico_release_parse_platform(mutation, strlen(mutation), &release) != ESP_OK);
    strcpy(mutation, buffer); replace_once(mutation, sizeof(mutation), "{\"releaseId\"", "{\"version\":\"0.5.0-beta.13\",\"releaseId\"");
    assert(pico_release_parse_platform(mutation, strlen(mutation), &release) != ESP_OK);
    strcpy(mutation, buffer);
    strcat(mutation, " trailing");
    assert(pico_release_parse_platform(mutation, strlen(mutation), &release) != ESP_OK);
    // 空说明与 2000 字符平台说明均可接收；长说明按字节上限和 UTF-8 边界截断。/ Empty and long platform notes are accepted; long notes truncate on a UTF-8 boundary.
    strcpy(mutation, buffer); replace_once(mutation, sizeof(mutation), "S31 platform OTA test", "");
    assert(pico_release_parse_platform(mutation, strlen(mutation), &release) == ESP_OK && release.notes[0] == 0);
    char long_notes[1800]; long_notes[0] = 0;
    for (int i = 0; i < 500; ++i) strcat(long_notes, "测");
    strcpy(mutation, buffer); replace_once(mutation, sizeof(mutation), "S31 platform OTA test", long_notes);
    assert(pico_release_parse_platform(mutation, strlen(mutation), &release) == ESP_OK);
    assert(strlen(release.notes) == 381 && strlen(release.notes) % 3 == 0 && (unsigned char)release.notes[378] >= 0xe0);
    long_notes[0] = 0;
    for (int i = 0; i < 500; ++i) strcat(long_notes, "A");
    strcpy(mutation, buffer); replace_once(mutation, sizeof(mutation), "S31 platform OTA test", long_notes);
    assert(pico_release_parse_platform(mutation, strlen(mutation), &release) == ESP_OK);
    assert(strlen(release.notes) == 383 && release.notes[382] == 'A');
    puts("PASS: S31 platform latest schema, pinned app URL, bounded size/hash/version/stamp, notes truncation, duplicates/trailing payload and publishedAt ordering");
    return 0;
}
