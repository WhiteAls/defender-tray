#include <stdio.h>
#include "../src/defender.h"
#include "../src/i18n.h"
#include "../src/strutil.h"

static int g_passed = 0;
static int g_failed = 0;

#define ASSERT(cond)                                                                   \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                   \
            return 0;                                                                  \
        }                                                                              \
    } while (0)

#define RUN_TEST(fn)                                                                   \
    do {                                                                               \
        if (fn()) {                                                                    \
            g_passed++;                                                                \
        } else {                                                                       \
            g_failed++;                                                                \
            printf("FAILED: %s\n", #fn);                                               \
        }                                                                              \
    } while (0)

static int test_wstr_bounds_and_eq(void) {
    wchar_t buf[5];
    wstr_copy(buf, 5, L"abcdef");
    ASSERT(wstr_eq(buf, L"abcd"));
    ASSERT(!wstr_eq(buf, L"abc"));
    ASSERT(!wstr_eq(buf, L"abcde"));

    size_t pos = 0;
    wstr_append(buf, 5, &pos, L"hi");
    wstr_append(buf, 5, &pos, L"world");
    ASSERT(pos == 4);
    ASSERT(wstr_eq(buf, L"hiwo"));

    /* Zero capacity must be a safe no-op without writing past buffer. */
    wstr_copy(buf, 0, L"x");
    ASSERT(wstr_eq(buf, L"hiwo"));
    return 1;
}

static int test_xml_escaping(void) {
    wchar_t buf[64];
    size_t pos = 0;
    xml_append_escaped(buf, 64, &pos, L"C:\\a&b\\<c>\"d\"'e'.exe");
    ASSERT(wstr_eq(buf, L"C:\\a&amp;b\\&lt;c&gt;&quot;d&quot;&apos;e&apos;.exe"));

    /* Tiny capacity must stop cleanly before overflowing 6-char entities. */
    wchar_t tiny[10];
    pos = 0;
    xml_append_escaped(tiny, 10, &pos, L"ab&cd");
    ASSERT(pos < 10);
    ASSERT(tiny[pos] == L'\0');
    return 1;
}

static int test_resolve_defender_state(void) {
    ASSERT(resolve_defender_state(FALSE, FALSE, FALSE, FALSE) == DEF_STATE_OFF);
    ASSERT(resolve_defender_state(FALSE, TRUE, FALSE, FALSE) == DEF_STATE_OFF);
    ASSERT(resolve_defender_state(TRUE, TRUE, TRUE, FALSE) == DEF_STATE_OFF);
    /* Tamper Protection overrides local Group Policy disable values. */
    ASSERT(resolve_defender_state(TRUE, TRUE, FALSE, TRUE) == DEF_STATE_TAMPER_LOCKED);
    ASSERT(resolve_defender_state(TRUE, TRUE, FALSE, FALSE) == DEF_STATE_TAMPER_LOCKED);
    ASSERT(resolve_defender_state(TRUE, FALSE, FALSE, TRUE) == DEF_STATE_OFF);
    ASSERT(resolve_defender_state(TRUE, FALSE, FALSE, FALSE) == DEF_STATE_ON);
    return 1;
}

static int test_i18n_tables_and_bounds(void) {
    size_t count = i18n_count();
    ASSERT(count >= 2);
    ASSERT(wstr_eq(i18n_locale_name(0), L"English"));
    ASSERT(wstr_eq(i18n_locale_name(count), L""));

    /* Verify every generated StrId resolves to a non-empty string. */
    i18n_init();
    for (int id = 0; id < STR_COUNT; id++) {
        ASSERT(i18n_str((StrId)id)[0] != L'\0');
    }
    ASSERT(wstr_eq(i18n_str(STR_COUNT), L""));
    return 1;
}

int main(void) {
    RUN_TEST(test_wstr_bounds_and_eq);
    RUN_TEST(test_xml_escaping);
    RUN_TEST(test_resolve_defender_state);
    RUN_TEST(test_i18n_tables_and_bounds);

    printf("C tests: %d passed, %d failed\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
