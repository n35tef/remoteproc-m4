#include "command.h"

#include "board.h"
#include "gpio.h"
#include "rpmsg.h"
#include "system.h"
#include "trace.h"

#include <stdbool.h>

static const struct gpio_pin led_pin = {
    .bank = BOARD_LED_BANK,
    .pin = BOARD_LED_PIN,
};

static uint32_t blink_period_ms;
static uint32_t blink_last_ms;

/* ------------------------------------------------------------------------- */

static bool led_state(void)
{
    bool level = gpio_read_output(led_pin);

#if BOARD_LED_ACTIVE_LOW
    return !level;
#else
    return level;
#endif
}

static void led_set(bool on)
{
#if BOARD_LED_ACTIVE_LOW
    gpio_write(led_pin, !on);
#else
    gpio_write(led_pin, on);
#endif
}

/* ------------------------------------------------------------------------- */

struct reply {
    char buf[128];
    size_t len;
};

static void reply_char(struct reply *r, char c)
{
    if (r->len < sizeof(r->buf)) {
        r->buf[r->len++] = c;
    }
}

static void reply_str(struct reply *r, const char *s)
{
    while (*s != '\0') {
        reply_char(r, *s++);
    }
}

static void reply_uint(struct reply *r, uint32_t value)
{
    char tmp[10];
    unsigned int n = 0;

    do {
        tmp[n++] = (char)('0' + (value % 10U));
        value /= 10U;
    } while (value != 0U && n < sizeof(tmp));

    while (n > 0U) {
        reply_char(r, tmp[--n]);
    }
}

static void reply_send(struct reply *r, uint32_t dst)
{
    reply_char(r, '\n');

    if (!rpmsg_send(dst, r->buf, r->len)) {
        trace_printf("cmd: reply dropped, no tx buffer\n");
    }
}

/* ------------------------------------------------------------------------- */

/* Case-sensitive prefix match that also requires a word boundary. */
static bool word_is(const char *tok, size_t tok_len, const char *word)
{
    size_t i = 0;

    while (word[i] != '\0') {
        if (i >= tok_len || tok[i] != word[i]) {
            return false;
        }
        i++;
    }

    return i == tok_len;
}

static bool is_space(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

/*
 * Splits `line` into whitespace-separated tokens. Returns the token count and
 * fills in pointers and lengths, so nothing has to be copied or NUL-terminated.
 */
static size_t tokenize(const char *line, size_t len, const char *tok[],
                       size_t tok_len[], size_t max_tokens)
{
    size_t count = 0;
    size_t i = 0;

    while (i < len && count < max_tokens) {
        while (i < len && is_space(line[i])) {
            i++;
        }
        if (i >= len) {
            break;
        }

        tok[count] = &line[i];

        size_t start = i;
        while (i < len && !is_space(line[i])) {
            i++;
        }
        tok_len[count] = i - start;
        count++;
    }

    return count;
}

static bool parse_uint(const char *s, size_t len, uint32_t *out)
{
    uint32_t value = 0;

    if (len == 0U) {
        return false;
    }

    for (size_t i = 0; i < len; i++) {
        if (s[i] < '0' || s[i] > '9') {
            return false;
        }
        value = value * 10U + (uint32_t)(s[i] - '0');
    }

    *out = value;
    return true;
}

/* ------------------------------------------------------------------------- */

void command_init(void)
{
    gpio_config_output(led_pin, BOARD_LED_ACTIVE_LOW ? true : false);
    blink_period_ms = 0;
    blink_last_ms = millis();

    trace_printf("cmd: LED on %s, GND on header pin %u\n", BOARD_LED_NAME,
                 BOARD_LED_GND_PIN);
}

void command_tick(void)
{
    uint32_t now;

    if (blink_period_ms == 0U) {
        return;
    }

    now = millis();
    if ((now - blink_last_ms) >= blink_period_ms) {
        blink_last_ms = now;
        led_set(!led_state());
    }
}

void command_handle(uint32_t src, const void *data, size_t len)
{
    const char *line = (const char *)data;
    const char *tok[4];
    size_t tok_len[4];
    size_t ntok;
    struct reply r;

    r.len = 0;

    ntok = tokenize(line, len, tok, tok_len, 4);

    if (ntok == 0U) {
        /* Bare newline, typically from `echo`. Stay quiet. */
        return;
    }

    if (word_is(tok[0], tok_len[0], "led")) {
        if (ntok < 2U) {
            reply_str(&r, "err: led on|off|toggle");
            reply_send(&r, src);
            return;
        }

        if (word_is(tok[1], tok_len[1], "on")) {
            blink_period_ms = 0;
            led_set(true);
        } else if (word_is(tok[1], tok_len[1], "off")) {
            blink_period_ms = 0;
            led_set(false);
        } else if (word_is(tok[1], tok_len[1], "toggle")) {
            blink_period_ms = 0;
            led_set(!led_state());
        } else {
            reply_str(&r, "err: led on|off|toggle");
            reply_send(&r, src);
            return;
        }

        reply_str(&r, "ok led=");
        reply_uint(&r, led_state() ? 1U : 0U);
        reply_send(&r, src);
        return;
    }

    if (word_is(tok[0], tok_len[0], "blink")) {
        uint32_t period;

        if (ntok < 2U || !parse_uint(tok[1], tok_len[1], &period)) {
            reply_str(&r, "err: blink <ms>, 0 stops");
            reply_send(&r, src);
            return;
        }

        blink_period_ms = period;
        blink_last_ms = millis();

        if (period == 0U) {
            reply_str(&r, "ok blink=off");
        } else {
            reply_str(&r, "ok blink=");
            reply_uint(&r, period);
            reply_str(&r, "ms");
        }
        reply_send(&r, src);
        return;
    }

    if (word_is(tok[0], tok_len[0], "gpio")) {
        if (ntok >= 2U && word_is(tok[1], tok_len[1], "rd")) {
            reply_str(&r, "ok gpio=");
            reply_uint(&r, gpio_read(led_pin) ? 1U : 0U);
            reply_send(&r, src);
            return;
        }

        reply_str(&r, "err: gpio rd");
        reply_send(&r, src);
        return;
    }

    if (word_is(tok[0], tok_len[0], "ping")) {
        reply_str(&r, "pong");
        reply_send(&r, src);
        return;
    }

    if (word_is(tok[0], tok_len[0], "uptime")) {
        reply_str(&r, "ok uptime=");
        reply_uint(&r, millis());
        reply_str(&r, "ms");
        reply_send(&r, src);
        return;
    }

    if (word_is(tok[0], tok_len[0], "help")) {
        reply_str(&r, "led on|off|toggle, blink <ms>, gpio rd, ping, uptime, "
                      "help  [led=" BOARD_LED_NAME "]");
        reply_send(&r, src);
        return;
    }

    reply_str(&r, "err: unknown command, try help");
    reply_send(&r, src);
}
