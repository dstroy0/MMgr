#include "verba_scribo/verba_forma.h"
#include "verba_scribo/verba_linea.h"

#include "guard_page.h"
#include "unity.h"

#include "embed_types.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

static char s_line_buffer[512];
static char s_expected_text[512];
static char s_flushed_text[512];
static embed_word s_flushed_length;

void setUp(void)
{
    memset(s_line_buffer, 0x7F, EMBED_SIZEOF(s_line_buffer));
    memset(s_expected_text, 0, EMBED_SIZEOF(s_expected_text));
    s_flushed_length = 0u;
}

void tearDown(void)
{
}

static VerbaLinea line_over_buffer(embed_word capacity)
{
    const VerbaLinea line = {s_line_buffer, capacity, 0u, EMBED_NULL, EMBED_NULL, 0u};
    return line;
}

// Takes every byte a line passes it, in order, and reports them taken
static int flushed_text_append(void *context, const char *bytes, embed_word size)
{
    (void)context;
    memcpy(s_flushed_text + s_flushed_length, bytes, size);
    s_flushed_length += size;
    return 1;
}

// The host C library is the oracle: the same format and the same arguments must give the same text and length
#define FORMA_AGREES_WITH_SNPRINTF(...)                                                                                \
    do                                                                                                                 \
    {                                                                                                                  \
        VerbaLinea line = line_over_buffer(EMBED_SIZEOF(s_line_buffer));                                               \
        const embed_word answered_length = MMGR_LINE_FORMAT(&line, __VA_ARGS__);                                       \
        (void)mmgr_line_finish(&line);                                                                                 \
        const int expected_length = snprintf(s_expected_text, EMBED_SIZEOF(s_expected_text), __VA_ARGS__);             \
        TEST_ASSERT_EQUAL_STRING(s_expected_text, s_line_buffer);                                                      \
        TEST_ASSERT_EQUAL_UINT((embed_word)expected_length, answered_length);                                          \
    } while (0)

// Puts the bytes of one argument where a call puts them: one word where they fit, else the words that hold them,
// from a multiple of that word count
static void argument_bytes_place(embed_word *argument_words, embed_word *word_count, const void *value,
                                 embed_word value_bytes, embed_word widened_word)
{
    if (value_bytes <= EMBED_SIZEOF(embed_word))
    {
        argument_words[*word_count] = widened_word;
        *word_count += 1u;
        return;
    }
    const embed_word words_taken = value_bytes / EMBED_SIZEOF(embed_word);

    *word_count = ((*word_count + words_taken - 1u) / words_taken) * words_taken;
    memcpy(&argument_words[*word_count], value, value_bytes);
    *word_count += words_taken;
}

static void int_argument_place(embed_word *argument_words, embed_word *word_count, int value)
{
    argument_bytes_place(argument_words, word_count, &value, EMBED_SIZEOF(value), (embed_word)(unsigned int)value);
}

static void text_argument_place(embed_word *argument_words, embed_word *word_count, const char *value)
{
    argument_bytes_place(argument_words, word_count, &value, EMBED_SIZEOF(value), (embed_word)(embed_address)value);
}

static void long_long_argument_place(embed_word *argument_words, embed_word *word_count, long long value)
{
    argument_bytes_place(argument_words, word_count, &value, EMBED_SIZEOF(value),
                         (embed_word)(unsigned long long)value);
}

static void double_argument_place(embed_word *argument_words, embed_word *word_count, double value)
{
    embed_u64 double_bits = 0u;

    memcpy(&double_bits, &value, EMBED_SIZEOF(double_bits));
    argument_bytes_place(argument_words, word_count, &value, EMBED_SIZEOF(value), (embed_word)double_bits);
}

static embed_word argument_words_format(const char *format, const embed_word *argument_words, embed_word word_count)
{
    VerbaLinea line = line_over_buffer(EMBED_SIZEOF(s_line_buffer));
    const embed_word answered_length =
        EMBED_CALL(mmgr_line_format_words, VerbaFormaCfg, .line = &line, .format = format,
                   .argument_words = argument_words, .word_count = word_count);

    (void)mmgr_line_finish(&line);
    return answered_length;
}

void test_text_with_no_conversion_goes_out_whole(void)
{
    FORMA_AGREES_WITH_SNPRINTF("plain text, no conversion");
    FORMA_AGREES_WITH_SNPRINTF("");
}

void test_signed_and_unsigned_integers_agree_with_the_c_library(void)
{
    FORMA_AGREES_WITH_SNPRINTF("%d %i %u", 42, -42, 42u);
    FORMA_AGREES_WITH_SNPRINTF("%d|%d|%u", 2147483647, (-2147483647 - 1), 4294967295u);
    FORMA_AGREES_WITH_SNPRINTF("%d %d", 0, -1);
}

void test_flags_field_width_and_precision_of_integers_agree(void)
{
    FORMA_AGREES_WITH_SNPRINTF("[%5d][%-5d][%05d][%+d][% d][%+5d][%-+5d]", 42, 42, -42, 42, 42, -3, 3);
    FORMA_AGREES_WITH_SNPRINTF("[%.3d][%.0d][%.0d][%8.3d][%-8.3d][%08.3d]", 7, 0, 5, -7, 7, 7);
    FORMA_AGREES_WITH_SNPRINTF("[%x][%X][%#x][%#X][%#x][%o][%#o][%#o][%.0o][%#.0o]", 0xabcdefu, 0xabcdefu, 255u, 255u,
                               0u, 8u, 8u, 0u, 0u, 0u);
    FORMA_AGREES_WITH_SNPRINTF("[%08x][%#010x][%-#10x][%5x][%.6X]", 0xbeefu, 0xbeefu, 0xbeefu, 0u, 0x1fu);
    FORMA_AGREES_WITH_SNPRINTF("[%#.5o][%03d][%02x]", 8u, 12345, 0xabcu);
}

void test_the_0_flag_with_the_minus_flag_puts_spaces_after_the_text(void)
{
    VerbaLinea line = line_over_buffer(EMBED_SIZEOF(s_line_buffer));

    TEST_ASSERT_EQUAL_UINT(19u, MMGR_LINE_FORMAT(&line, "[%-05d][%-010.2f]", 42, 2.5));
    (void)mmgr_line_finish(&line);
    TEST_ASSERT_EQUAL_STRING("[42   ][2.50      ]", s_line_buffer);
}

void test_length_modifiers_cut_and_widen_integers_as_the_c_library_does(void)
{
    FORMA_AGREES_WITH_SNPRINTF("%hhd %hhu %hd %hu", 255, 511, 65535, 131071);
    FORMA_AGREES_WITH_SNPRINTF("%ld %lu %lld %llu", -5L, 5UL, (long long)((embed_i64)(-9223372036854775807LL - 1)),
                               (unsigned long long)(~(embed_u64)0u));
    FORMA_AGREES_WITH_SNPRINTF("%zu %jd %llx %llX", (embed_address)12345u, (intmax_t)-9, 0x0123456789abcdefULL,
                               0xfedcba9876543210ULL);
    FORMA_AGREES_WITH_SNPRINTF("%td %td", (embed_i64)-77, (embed_i64)77);
}

void test_texts_and_characters_agree(void)
{
    FORMA_AGREES_WITH_SNPRINTF("[%s][%10s][%-10s][%.3s][%10.2s][%-10.2s]", "abc", "abc", "abc", "abcdef", "abcdef",
                               "abcdef");
    FORMA_AGREES_WITH_SNPRINTF("[%c][%5c][%-5c][%%]", 'x', 'y', 'z');
}

void test_a_field_width_and_a_precision_of_star_read_ints(void)
{
    FORMA_AGREES_WITH_SNPRINTF("[%*d][%-*d][%*d][%.*s][%.*d]", 6, 42, 6, 42, -6, 42, 2, "abcdef", 4, 7);
    FORMA_AGREES_WITH_SNPRINTF("[%.*s]", -1, "whole");
}

void test_fixed_exponent_and_general_forms_agree(void)
{
    FORMA_AGREES_WITH_SNPRINTF("%f %.2f %.0f %.3f", 3.14159, -2.5, 7.25, 1e-5);
    FORMA_AGREES_WITH_SNPRINTF("%e %.3e %E %.0e", 3.14159, -123456.789, 0.000123, 5.0);
    FORMA_AGREES_WITH_SNPRINTF("%g %g %g %g %G %.3g", 100000.0, 1000000.0, 0.0001, 0.00001, 1.5e-10, 3.14159);
    FORMA_AGREES_WITH_SNPRINTF("[%10.3f][%-10.2f][%+f][%08.2f][% f][%+08.2f][%010.3e]", 3.14159, 2.5, 1.0, -3.5, 2.0,
                               3.5, 12.5);
    FORMA_AGREES_WITH_SNPRINTF("%f %e %g", 0.0, 0.0, 0.0);
    FORMA_AGREES_WITH_SNPRINTF("%.2f %.1f", -0.0, 1e15);
    FORMA_AGREES_WITH_SNPRINTF("[%.0g][%02f]", 3.7, 3.5);
}

void test_a_nan_takes_spaces_and_no_zeros(void)
{
    FORMA_AGREES_WITH_SNPRINTF("[%f][%F][%08f][%-8e]", (double)NAN, (double)NAN, (double)NAN, (double)NAN);
}

void test_an_argument_of_another_tag_converts_as_a_cast_in_c_does(void)
{
    int address_target = 0;
    VerbaLinea line = line_over_buffer(EMBED_SIZEOF(s_line_buffer));
    const embed_word answered_length = MMGR_LINE_FORMAT(
        &line, "%d|%llx|%.1f|%.1f|%.1f|%p", -2.75, (void *)&address_target, -3, 4u, (void *)&address_target, 0x1234u);

    (void)mmgr_line_finish(&line);
    const int expected_length = snprintf(s_expected_text, EMBED_SIZEOF(s_expected_text), "-2|%llx|-3.0|4.0|0.0|0x1234",
                                         (unsigned long long)(embed_address)&address_target);

    TEST_ASSERT_EQUAL_STRING(s_expected_text, s_line_buffer);
    TEST_ASSERT_EQUAL_UINT((embed_word)expected_length, answered_length);
}

void test_an_infinity_takes_spaces_and_upper_case_where_the_specifier_is(void)
{
    FORMA_AGREES_WITH_SNPRINTF("[%f][%F][%8f][%-8f][%08f][%+f]", (double)INFINITY, (double)INFINITY, (double)INFINITY,
                               -(double)INFINITY, (double)INFINITY, (double)INFINITY);
}

void test_an_address_goes_out_as_0x_and_lower_case_hex(void)
{
    int address_target = 0;
    VerbaLinea line = line_over_buffer(EMBED_SIZEOF(s_line_buffer));
    const embed_word answered_length = MMGR_LINE_FORMAT(&line, "%p", (void *)&address_target);

    (void)mmgr_line_finish(&line);
    // The C library of the host writes %p in its own form, and so the expected text comes from %llx
    const int expected_length = snprintf(s_expected_text, EMBED_SIZEOF(s_expected_text), "0x%llx",
                                         (unsigned long long)(embed_address)&address_target);

    TEST_ASSERT_EQUAL_STRING(s_expected_text, s_line_buffer);
    TEST_ASSERT_EQUAL_UINT((embed_word)expected_length, answered_length);
}

void test_a_null_text_goes_out_as_null_in_brackets(void)
{
    VerbaLinea line = line_over_buffer(EMBED_SIZEOF(s_line_buffer));
    const char *const missing_text = EMBED_NULL;

    TEST_ASSERT_EQUAL_UINT(8u, MMGR_LINE_FORMAT(&line, "[%s]", missing_text));
    (void)mmgr_line_finish(&line);
    TEST_ASSERT_EQUAL_STRING("[(null)]", s_line_buffer);
}

void test_n_stores_nothing_and_takes_its_argument(void)
{
    int stored_count = 77;
    VerbaLinea line = line_over_buffer(EMBED_SIZEOF(s_line_buffer));

    TEST_ASSERT_EQUAL_UINT(5u, MMGR_LINE_FORMAT(&line, "ab%ncd%d", &stored_count, 1));
    (void)mmgr_line_finish(&line);
    TEST_ASSERT_EQUAL_STRING("abcd1", s_line_buffer);
    TEST_ASSERT_EQUAL_INT(77, stored_count);
}

void test_a_specifier_out_of_the_list_goes_out_as_its_text(void)
{
    VerbaLinea line = line_over_buffer(EMBED_SIZEOF(s_line_buffer));

    TEST_ASSERT_EQUAL_UINT(7u, MMGR_LINE_FORMAT(&line, "a%-5yb%d", 3));
    (void)mmgr_line_finish(&line);
    TEST_ASSERT_EQUAL_STRING("a%-5yb3", s_line_buffer);
}

void test_a_format_that_ends_inside_a_specification_writes_the_text_before_it(void)
{
    VerbaLinea line = line_over_buffer(EMBED_SIZEOF(s_line_buffer));

    TEST_ASSERT_EQUAL_UINT(3u, MMGR_LINE_FORMAT(&line, "abc%-5"));
    (void)mmgr_line_finish(&line);
    TEST_ASSERT_EQUAL_STRING("abc", s_line_buffer);
}

void test_a_conversion_past_the_last_argument_reads_zero(void)
{
    VerbaLinea line = line_over_buffer(EMBED_SIZEOF(s_line_buffer));
    const VerbaFormaArgument arguments[] = {mmgr_forma_address_tag("%d|%s|%f|%d"), mmgr_forma_signed_tag(4)};

    (void)EMBED_CALL(mmgr_line_format, VerbaFormaCfg, .line = &line, .arguments = arguments, .argument_count = 2u);
    (void)mmgr_line_finish(&line);
    TEST_ASSERT_EQUAL_STRING("4|(null)|0.000000|0", s_line_buffer);
}

void test_no_format_writes_nothing_and_answers_zero(void)
{
    VerbaLinea line = line_over_buffer(EMBED_SIZEOF(s_line_buffer));
    const VerbaFormaArgument not_an_address[] = {mmgr_forma_signed_tag(1)};

    TEST_ASSERT_EQUAL_UINT(0u, EMBED_CALL(mmgr_line_format, VerbaFormaCfg, .line = &line, .arguments = not_an_address,
                                          .argument_count = 0u));
    TEST_ASSERT_EQUAL_UINT(0u, EMBED_CALL(mmgr_line_format, VerbaFormaCfg, .line = &line, .arguments = not_an_address,
                                          .argument_count = 1u));
    const VerbaFormaArgument null_address[] = {mmgr_forma_address_tag(EMBED_NULL)};

    TEST_ASSERT_EQUAL_UINT(0u, EMBED_CALL(mmgr_line_format, VerbaFormaCfg, .line = &line, .arguments = null_address,
                                          .argument_count = 1u));
    TEST_ASSERT_EQUAL_UINT(0u, EMBED_CALL(mmgr_line_format_words, VerbaFormaCfg, .line = &line, .format = EMBED_NULL));
    TEST_ASSERT_EQUAL_UINT(0u, line.at);
}

void test_a_line_with_no_flush_holds_what_fits_and_the_answer_counts_the_whole(void)
{
    VerbaLinea line = line_over_buffer(8u);

    TEST_ASSERT_EQUAL_UINT(14u, MMGR_LINE_FORMAT(&line, "%s-%d", "abcdefghij", 123));
    TEST_ASSERT_EQUAL_STRING("abcdefg", s_line_buffer);
    TEST_ASSERT_EQUAL_HEX8(0x7F, (embed_u8)s_line_buffer[8]);
}

void test_a_line_with_a_flush_passes_the_whole_output(void)
{
    VerbaLinea line = line_over_buffer(8u);

    line.flush = flushed_text_append;
    const embed_word answered_length =
        MMGR_LINE_FORMAT(&line, "%s|%08.3f|%-6x|%c", "abcdefghijklmn", 3.14159, 0xabu, 'z');
    (void)mmgr_line_flush(&line);
    s_flushed_text[s_flushed_length] = '\0';
    const int expected_length = snprintf(s_expected_text, EMBED_SIZEOF(s_expected_text), "%s|%08.3f|%-6x|%c",
                                         "abcdefghijklmn", 3.14159, 0xabu, 'z');

    TEST_ASSERT_EQUAL_STRING(s_expected_text, s_flushed_text);
    TEST_ASSERT_EQUAL_UINT((embed_word)expected_length, answered_length);
}

void test_the_list_takes_twenty_three_arguments(void)
{
    FORMA_AGREES_WITH_SNPRINTF("%d%d%d%d%d%d%d%d%d%d%d%d%d%d%d%d%d%d%d%d%d%d%d", 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12,
                               13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23);
}

void test_the_macro_evaluates_each_argument_one_time(void)
{
    int evaluation_count = 0;
    VerbaLinea line = line_over_buffer(EMBED_SIZEOF(s_line_buffer));

    (void)MMGR_LINE_FORMAT(&line, "%d %d %d", evaluation_count += 1, evaluation_count += 1, evaluation_count += 1);
    TEST_ASSERT_EQUAL_INT(3, evaluation_count);
}

void test_argument_words_of_a_version_text_give_the_text(void)
{
    embed_word argument_words[16] = {0};
    embed_word word_count = 0u;

    int_argument_place(argument_words, &word_count, 4863);
    text_argument_place(argument_words, &word_count, "a3a4459");
    text_argument_place(argument_words, &word_count, "Oct 28 2025");
    text_argument_place(argument_words, &word_count, "14:30:06");
    TEST_ASSERT_EQUAL_UINT(33u, argument_words_format("%d,%s,%s,%s", argument_words, word_count));
    TEST_ASSERT_EQUAL_STRING("4863,a3a4459,Oct 28 2025,14:30:06", s_line_buffer);
}

void test_argument_words_of_bytes_give_upper_case_hex_in_two_digits(void)
{
    embed_word argument_words[16] = {0};
    embed_word word_count = 0u;

    int_argument_place(argument_words, &word_count, 0x0a);
    int_argument_place(argument_words, &word_count, 0xb1);
    int_argument_place(argument_words, &word_count, 0x2c);
    TEST_ASSERT_EQUAL_UINT(10u, argument_words_format("ESP_%02X%02X%02X", argument_words, word_count));
    TEST_ASSERT_EQUAL_STRING("ESP_0AB12C", s_line_buffer);
}

void test_argument_words_of_64_bits_start_at_their_own_alignment(void)
{
    embed_word argument_words[16] = {0};
    embed_word word_count = 0u;

    int_argument_place(argument_words, &word_count, -3);
    long_long_argument_place(argument_words, &word_count, -1234567890123LL);
    int_argument_place(argument_words, &word_count, 9);
    double_argument_place(argument_words, &word_count, 2.5);
    (void)argument_words_format("%d|%lld|%d|%.2f", argument_words, word_count);
    snprintf(s_expected_text, EMBED_SIZEOF(s_expected_text), "%d|%lld|%d|%.2f", -3, -1234567890123LL, 9, 2.5);
    TEST_ASSERT_EQUAL_STRING(s_expected_text, s_line_buffer);
}

void test_argument_words_of_a_short_and_a_character_take_one_word_each(void)
{
    embed_word argument_words[16] = {0};
    embed_word word_count = 0u;
    const short short_value = -5;
    const unsigned char character_value = 200u;

    // Explicit casts take each value as the word that a call passes
    argument_bytes_place(argument_words, &word_count, &short_value, EMBED_SIZEOF(short_value),
                         (embed_word)(unsigned int)(int)short_value);
    argument_bytes_place(argument_words, &word_count, &character_value, EMBED_SIZEOF(character_value),
                         (embed_word)character_value);
    TEST_ASSERT_EQUAL_UINT(2u, word_count);
    int_argument_place(argument_words, &word_count, 7);
    (void)argument_words_format("%hd|%hhu|%d", argument_words, word_count);
    TEST_ASSERT_EQUAL_STRING("-5|200|7", s_line_buffer);
}

void test_a_field_width_and_a_precision_past_the_max_go_down_to_it(void)
{
    VerbaLinea wide_line = line_over_buffer(8u);
    VerbaLinea star_line = line_over_buffer(8u);
    VerbaLinea precise_line = line_over_buffer(8u);

    TEST_ASSERT_EQUAL_UINT(4096u, MMGR_LINE_FORMAT(&wide_line, "%5000d", 7));
    TEST_ASSERT_EQUAL_UINT(4096u, MMGR_LINE_FORMAT(&star_line, "%*d", 5000, 7));
    TEST_ASSERT_EQUAL_UINT(4096u, MMGR_LINE_FORMAT(&precise_line, "%.5000d", 7));
}

void test_argument_words_past_the_last_read_zero(void)
{
    embed_word argument_words[4] = {0};
    embed_word word_count = 0u;

    int_argument_place(argument_words, &word_count, 6);
    (void)argument_words_format("%d %d %lld", argument_words, word_count);
    TEST_ASSERT_EQUAL_STRING("6 0 0", s_line_buffer);
}

void test_a_64_bit_value_that_starts_inside_the_words_and_ends_past_them_reads_zero(void)
{
    embed_word argument_words[16] = {0};
    embed_word word_count = 0u;

    int_argument_place(argument_words, &word_count, 6);
    int_argument_place(argument_words, &word_count, 7);
    int_argument_place(argument_words, &word_count, 8);
    (void)argument_words_format("%d %lld", argument_words, word_count);
    // A word of 64 bits holds the value alone, and so the second word is the value. A narrower word gives a value
    // whose first word is the last word, and its other words lie past the end
    TEST_ASSERT_EQUAL_STRING((EMBED_SIZEOF(embed_word) >= EMBED_SIZEOF(long long)) ? "6 7" : "6 0", s_line_buffer);
}
