/* string.c - String utility implementations */
#include "string.h"

size_t strlen(const char* str) {
    size_t len = 0;
    while (str[len]) {
        len++;
    }
    return len;
}

int strcmp(const char* str1, const char* str2) {
    while (*str1 && (*str1 == *str2)) {
        str1++;
        str2++;
    }
    return *(unsigned char*)str1 - *(unsigned char*)str2;
}

char* strcpy(char* dest, const char* src) {
    char* original_dest = dest;
    while ((*dest++ = *src++));
    return original_dest;
}

/* Copies at most n-1 characters and always terminates the string */
char* strncpy(char* dest, const char* src, size_t n) {
    size_t i = 0;
    if (n == 0) {
        return dest;
    }
    while (i < n - 1 && src[i]) {
        dest[i] = src[i];
        i++;
    }
    dest[i] = '\0';
    return dest;
}

void* memset(void* dest, int value, size_t n) {
    uint8_t* d = (uint8_t*)dest;
    while (n--) {
        *d++ = (uint8_t)value;
    }
    return dest;
}

void* memcpy(void* dest, const void* src, size_t n) {
    uint8_t* d = (uint8_t*)dest;
    const uint8_t* s = (const uint8_t*)src;
    while (n--) {
        *d++ = *s++;
    }
    return dest;
}

/* Converts a decimal string to int. Returns -1 if it is not a number. */
int atoi(const char* str) {
    int value = 0;
    if (str == NULL || *str == '\0') {
        return -1;
    }
    while (*str) {
        if (*str < '0' || *str > '9') {
            return -1;
        }
        value = value * 10 + (*str - '0');
        str++;
    }
    return value;
}
