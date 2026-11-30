/*
 * utf8_util.h - 几个只在头文件里用的小工具（避免为一个函数单开 .c）
 */
#pragma once

#include <stddef.h>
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
