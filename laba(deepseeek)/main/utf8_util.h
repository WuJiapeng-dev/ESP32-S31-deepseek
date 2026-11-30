/*
 * utf8_util.h - 几个只在头文件里用的小工具（避免为一个函数单开 .c）
 */
#pragma once

#include <stddef.h>
#include <stdbool.h>
#include <string.h>

/* 把字符串按 UTF-8 字符边界截到不超过 max 字节，返回截断后的字节数。
 * 用于 Notify：BLE 单包长度有限，绝不能把一个汉字切成两半。 */
static inline size_t utf8_clip(const char *s, size_t len, size_t max)
{
    if (s == NULL || len <= max) {
        return len;
    }
    size_t n = max;
    while (n > 0 && ((unsigned char)s[n] & 0xC0) == 0x80) {
        n--;
    }
    return n;
}

/* 复制最多 max 字节（UTF-8 边界），结果以 0 结尾，返回实际字节数 */
static inline size_t utf8_copy_clip(char *dst, size_t dst_cap,
                                    const char *src, size_t max)
{
    size_t n = strlen(src);
    n = utf8_clip(src, n, max);
    if (n > dst_cap - 1) {
        n = dst_cap - 1;
    }
    memcpy(dst, src, n);
    dst[n] = '\0';
    return n;
}

/* 判断一段字节是否是完整合法的 UTF-8（末字节不能停在半个汉字上）。
 * 手机 MTU 只有 23 时，一次写包可能刚好把一个 3 字节汉字切成两半。 */
static inline bool utf8_complete(const char *s, size_t len)
{
    size_t i = 0;
    while (i < len) {
        unsigned char c = (unsigned char)s[i];
        size_t n;
        if (c < 0x80) {
            n = 1;
        } else if ((c & 0xE0) == 0xC0) {
            n = 2;
        } else if ((c & 0xF0) == 0xE0) {
            n = 3;
        } else if ((c & 0xF8) == 0xF0) {
            n = 4;
        } else {
            return false;
        }
        if (i + n > len) {
            return false;
        }
        for (size_t j = 1; j < n; j++) {
            if (((unsigned char)s[i + j] & 0xC0) != 0x80) {
                return false;
            }
        }
        i += n;
    }
    return true;
}
