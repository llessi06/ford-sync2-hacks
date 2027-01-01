#include "cluster_nav.h"
#include <limits.h>
#include <string.h>

static void whitespace(const char **json)
{
    while (**json && strchr(" \r\n\t", **json))
        ++*json;
}

static int take(const char **json, char ch)
{
    whitespace(json);
    if (**json != ch)
        return 0;
    ++*json;
    return 1;
}

static int literal(const char **json, const char *word)
{
    size_t n = strlen(word);
    if (strncmp(*json, word, n))
        return 0;
    *json += n;
    return 1;
}

static int hex4(const char **json, uint32_t *unit)
{
    unsigned n;
    *unit = 0;
    for (n = 0; n < 4; ++n) {
        unsigned char ch = **json;
        if (ch >= '0' && ch <= '9')
            ch -= '0';
        else if ((ch | 32) >= 'a' && (ch | 32) <= 'f')
            ch = (ch | 32) - 'a' + 10;
        else
            return 0;
        *unit = *unit * 16 + ch;
        ++*json;
    }
    return 1;
}

static int text(const char **json, uint16_t *out, unsigned capacity)
{
    static const char escapes[] = "\"\\/bfnrt";
    static const char controls[] = "\"\\/\b\f\n\r\t";
    unsigned n = 0;
    if (out)
        memset(out, 0, capacity * sizeof(*out));
    if (!take(json, '"'))
        return 0;
    while (**json != '"') {
        uint32_t ch = (unsigned char)**json;
        if (ch < 32)
            return 0;
        ++*json;
        if (ch == '\\') {
            const char *escape;
            if (!**json)
                return 0;
            ch = (unsigned char)*(*json)++;
            if (ch == 'u') {
                if (!hex4(json, &ch))
                    return 0;
                if (ch >= 0xd800 && ch <= 0xdbff) {
                    uint32_t low;
                    if (!literal(json, "\\u") || !hex4(json, &low) || low < 0xdc00 || low > 0xdfff)
                        return 0;
                    ch = 0x10000 + ((ch - 0xd800) << 10) + low - 0xdc00;
                } else if (ch >= 0xdc00 && ch <= 0xdfff) {
                    return 0;
                }
            } else {
                escape = strchr(escapes, (int)ch);
                if (!escape)
                    return 0;
                ch = (unsigned char)controls[escape - escapes];
            }
        } else if (ch >= 128) {
            unsigned bytes, i;
            static const uint32_t minimum[] = {0, 0x80, 0x800, 0x10000};
            if (ch < 0xc2 || ch > 0xf4)
                return 0;
            bytes = ch < 0xe0 ? 1 : ch < 0xf0 ? 2 : 3;
            ch &= (1u << (6 - bytes)) - 1;
            for (i = 0; i < bytes; ++i) {
                unsigned char next = **json;
                if ((next & 0xc0) != 0x80)
                    return 0;
                ++*json;
                ch = (ch << 6) | (next & 0x3f);
            }
            if (ch < minimum[bytes] || ch > 0x10ffff || (ch >= 0xd800 && ch <= 0xdfff))
                return 0;
        }
        if (out) {
            if (ch <= 0xffff && n + 1 < capacity)
                out[n++] = (uint16_t)(ch < 32 ? 32 : ch);
            else if (ch > 0xffff && n + 2 < capacity) {
                ch -= 0x10000;
                out[n++] = (uint16_t)(0xd800 + (ch >> 10));
                out[n++] = (uint16_t)(0xdc00 + (ch & 0x3ff));
            } else {
                out = NULL;
            }
        }
    }
    ++*json;
    return 1;
}

static int digit(char ch)
{
    return ch >= '0' && ch <= '9';
}

static int number(const char **json, int32_t *out)
{
    const char *p = *json;
    int negative = *p == '-', fractional = 0;
    uint32_t n = 0;

    p += negative;
    if (!digit(*p))
        return 0;
    if (*p == '0') {
        ++p;
    } else {
        do {
            if (n <= INT32_MAX / 10u)
                n = n * 10 + (unsigned)(*p - '0');
            else
                n = UINT32_MAX;
        } while (digit(*++p));
    }
    if (*p == '.') {
        fractional = 1;
        if (!digit(*++p))
            return 0;
        while (digit(*++p)) {}
    }
    if (*p == 'e' || *p == 'E') {
        fractional = 1;
        ++p;
        if (*p == '-' || *p == '+')
            ++p;
        if (!digit(*p))
            return 0;
        while (digit(*++p)) {}
    }
    if (out) {
        if (fractional || n > (uint32_t)INT32_MAX + negative)
            return 0;
        *out = negative ? -1 : (int32_t)n;
    }
    *json = p;
    return 1;
}

static int skip_value(const char **json, unsigned depth)
{
    char ch, end;
    whitespace(json);
    ch = **json;
    switch (ch) {
    case '"': return text(json, NULL, 0);
    case 't': return literal(json, "true");
    case 'f': return literal(json, "false");
    case 'n': return literal(json, "null");
    case '{':
    case '[':
        if (depth == 8)
            return 0;
        ++*json;
        end = ch == '{' ? '}' : ']';
        if (take(json, end))
            return 1;
        do {
            if (ch == '{' && (!text(json, NULL, 0) || !take(json, ':')))
                return 0;
            if (!skip_value(json, depth + 1))
                return 0;
        } while (take(json, ','));
        return take(json, end);
    default:
        return number(json, NULL);
    }
}

static int key_is(const uint16_t *key, const char *name)
{
    while (*name && *key == (unsigned char)*name) {
        ++key;
        ++name;
    }
    return !*key && !*name;
}

int nav_parse(const char *json, NavUpdate *update)
{
    memset(update, 0, sizeof(*update));
    update->status = update->maneuver = update->turn_meters = -1;
    update->destination_meters = update->eta_seconds = -1;
    update->roundabout_exit = -1;
    if (!take(&json, '{'))
        return 0;
    if (!take(&json, '}')) {
        do {
            uint16_t key[40];
            int32_t *value = NULL;
            if (!text(&json, key, sizeof(key) / sizeof(*key)) || !take(&json, ':'))
                return 0;
            whitespace(&json);
            if (key_is(key, "NaviStatus"))
                value = &update->status;
            else if (key_is(key, "NaviManeuverType"))
                value = &update->maneuver;
            else if (key_is(key, "NaviRoundaboutExit"))
                value = &update->roundabout_exit;
            else if (key_is(key, "NaviRemainDistance"))
                value = &update->turn_meters;
            else if (key_is(key, "NaviDistanceToDestination"))
                value = &update->destination_meters;
            else if (key_is(key, "NaviTimeToDestination"))
                value = &update->eta_seconds;
            else if (key_is(key, "NaviRoadName")) {
                if (!text(&json, update->street, NAV_STREET_UNITS))
                    return 0;
                continue;
            } else if (key_is(key, "NaviDestinationName")) {
                if (!text(&json, update->destination, NAV_DEST_UNITS))
                    return 0;
                update->has_destination = 1;
                continue;
            }
            if (value ? !(literal(&json, "null") || number(&json, value)) : !skip_value(&json, 0))
                return 0;
        } while (take(&json, ','));
        if (!take(&json, '}'))
            return 0;
    }
    whitespace(&json);
    return !*json;
}
