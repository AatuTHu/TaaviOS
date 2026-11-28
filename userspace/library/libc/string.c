#include "string.h"

void memcpy(void *dst, const void *src, uint32_t n) {
    uint8_t *d       = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    for (uint32_t i = 0; i < n; i++) d[i] = s[i];
}

void memset(void *ptr, int value, int size) {
    char *p = (char *)ptr;
    for (int i = 0; i < size; i++) {
        p[i] = value;
    }
}

int memcmp(const void *s1, const void *s2, size_t n) {
    const unsigned char *p1 = (const unsigned char *)s1;
    const unsigned char *p2 = (const unsigned char *)s2;

    for (size_t i = 0; i < n; i++) {
        if (p1[i] != p2[i]) {
            return (p1[i] < p2[i]) ? -1 : 1;
        }
    }

    return 0;
}
void *memmove(void *dest, const void *src, size_t n) {
    char *d       = dest;
    const char *s = src;
    if (d < s)
        while (n--)
            *d++ = *s++;
    else {
        char *lasts = (char *)s + (n - 1);
        char *lastd = d + (n - 1);
        while (n--)
            *lastd-- = *lasts--;
    }
    return dest;
}

int strlen(const char *s) {
    int i = 0;
    while (s[i]) i++;
    return i;
}

int strnlen(const char *s, int n) {
    int i = 0;
    while (i < n && s[i] != '\0') {
        i++;
    }
    return i;
}

int strcmp(const char *a, const char *b) {
    while (*a && *a == *b) {
        a++;
        b++;
    }
    return *a - *b;
}

int str_eq(char *a, char *b) {
    while (*a && *a == *b) {
        a++;
        b++;
    }
    return *a == *b;
}

int str_starts_with(const char *str, const char *prefix) {
    while (*prefix) {
        if (*str++ != *prefix++)
            return 0;
    }
    return 1;
}

void trim(char *str) {
    if (!str || *str == '\0') {
        return;
    }

    char *start = str;
    while (*start == ' ' || *start == '\t' || *start == '\n' || *start == '\r') {
        start++;
    }

    if (*start == '\0') {
        str[0] = '\0';
        return;
    }

    char *end = start + strlen(start) - 1;
    while (end > start && (*end == ' ' || *end == '\t' || *end == '\n' || *end == '\r')) {
        end--;
    }

    char *dest = str;
    while (start <= end) {
        *dest++ = *start++;
    }
    *dest = '\0';
}

void itoa(int n, char *buf) {
    int i          = 0;
    int isNegative = 0;

    if (n == 0) {
        buf[i++] = '0';
        buf[i]   = '\0';
        return;
    }

    if (n < 0) {
        isNegative = 1;
        n          = -n;
        buf[i++]   = '-';
    }

    while (n != 0) {
        int rem  = n % 10;
        buf[i++] = rem + '0';
        n /= 10;
    }

    int start = isNegative ? 1 : 0;
    int end   = i - 1;
    while (start < end) {
        char tmp   = buf[start];
        buf[start] = buf[end];
        buf[end]   = tmp;
        start++;
        end--;
    }

    buf[i] = '\0';
}

void strcpy(char *dest, const char *src) {
    while (*src != '\0') {
        *dest = *src;
        src++;
        dest++;
    }
    *dest = '\0';
}

void strncpy(char *dest, const char *src, uint32_t size) {
    uint32_t i;
    for (i = 0; i < size; i++) {
        if (src[i] != '\0') {
            dest[i] = src[i];
        } else {
            while (i < size) {
                dest[i++] = '\0';
            }
            break;
        }
    }
}

int atoi(const char *str) {
    int res = 0;
    int i   = 0;

    while (str[i] == ' ') {
        i++;
    }

    while (str[i] >= '0' && str[i] <= '9') {
        res = res * 10 + (str[i] - '0');
        i++;
    }

    return res;
}

int strcat(char *dst, const char *src, int max_len) {
    int dst_len = strlen(dst);
    int i       = 0;

    if (dst_len > 0 && dst[dst_len - 1] != '/' && src[0] != '/') {
        if (dst_len + 1 < max_len) {
            dst[dst_len]     = '/';
            dst[dst_len + 1] = '\0';
            dst_len++;
        }
    }

    while (src[i] != '\0' && (dst_len + i) < (max_len - 1)) {
        dst[dst_len + i] = src[i];
        i++;
    }
    dst[dst_len + i] = '\0';
    return 0;
}
