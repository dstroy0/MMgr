#include "verba_scribo/verba_linea.h"
#include "verba_scribo/verba_scribo.h"

#include "guard_page.h"
#include "unity.h"

#include "embed_types.h"
#include <math.h>
#include <string.h>

static char s_out[300];
static char s_passed[512];
static embed_word s_passed_size;

void setUp(void)
{
    for (embed_word at = 0u; at < EMBED_SIZEOF(s_out); at++)
    {
        s_out[at] = 0x7F;
    }
    s_passed_size = 0u;
}

void tearDown(void)
{
}

static VerbaLinea line_of(embed_word capacity)
{
    const VerbaLinea line = {s_out, capacity, 0u, EMBED_NULL, EMBED_NULL, 0u};
    return line;
}

// Takes every byte a line passes it, in order, and reports them taken
static int line_passed(void *context, const char *bytes, embed_word size)
{
    (void)context;
    for (embed_word at = 0u; at < size; at++)
    {
        s_passed[s_passed_size + at] = bytes[at];
    }
    s_passed_size += size;
    return 1;
}

static int line_refused(void *context, const char *bytes, embed_word size)
{
    (void)context;
    (void)bytes;
    (void)size;
    return 0;
}

void test_put_n_writes_the_bytes_and_finish_terminates_them(void)
{
    VerbaLinea line = line_of(16u);

    mmgr_line_put_n(&line, "abcdef", 3u);
    TEST_ASSERT_EQUAL_UINT(3u, line.at);
    TEST_ASSERT_EQUAL_UINT(3u, mmgr_line_finish(&line));
    TEST_ASSERT_EQUAL_STRING("abc", s_out);
}

void test_a_byte_is_held_back_for_the_terminator(void)
{
    VerbaLinea fits = line_of(8u);
    VerbaLinea over = line_of(8u);

    mmgr_line_put_n(&fits, "1234567", 7u);
    TEST_ASSERT_TRUE(mmgr_line_ok(&fits));
    mmgr_line_put_n(&over, "12345678", 8u);
    TEST_ASSERT_FALSE_MESSAGE(mmgr_line_ok(&over), "eight bytes do not fit a line of eight");
}

void test_a_write_past_the_room_fills_a_line_with_no_flush(void)
{
    VerbaLinea line = line_of(8u);

    mmgr_line_put(&line, "abc");
    mmgr_line_put(&line, "defghij");
    TEST_ASSERT_EQUAL_UINT(8u, line.at);
    TEST_ASSERT_FALSE(mmgr_line_ok(&line));
    TEST_ASSERT_EQUAL_UINT_MESSAGE(0u, mmgr_line_finish(&line), "a full line finishes at no length");
}

void test_a_full_line_takes_no_more(void)
{
    VerbaLinea line = line_of(4u);

    mmgr_line_put(&line, "toolong");
    mmgr_line_ch(&line, 'x');
    mmgr_line_decimal(&line, 7u, 1u);
    TEST_ASSERT_EQUAL_UINT(4u, line.at);
    TEST_ASSERT_FALSE(mmgr_line_ok(&line));
}

void test_put_measures_a_terminated_text(void)
{
    VerbaLinea line = line_of(32u);

    mmgr_line_put(&line, "hello");
    mmgr_line_put(&line, ", line");
    TEST_ASSERT_EQUAL_UINT(11u, mmgr_line_finish(&line));
    TEST_ASSERT_EQUAL_STRING("hello, line", s_out);
}

void test_put_max_writes_at_max_its_count(void)
{
    VerbaLinea line = line_of(32u);

    mmgr_line_put_max(&line, "abcdefgh", 3u);
    mmgr_line_put_max(&line, "xy", 10u);
    TEST_ASSERT_EQUAL_UINT(5u, mmgr_line_finish(&line));
    TEST_ASSERT_EQUAL_STRING("abcxy", s_out);
}

void test_put_columns_pads_with_spaces_after_the_text(void)
{
    VerbaLinea line = line_of(64u);

    mmgr_line_put_columns(&line, "ab", 5u);
    mmgr_line_put_columns(&line, "longer", 3u);
    mmgr_line_ch(&line, '|');
    TEST_ASSERT_EQUAL_STRING_LEN("ab   longer|", s_out, 12u);
    TEST_ASSERT_EQUAL_UINT(12u, line.at);
}

void test_put_columns_pads_past_one_run_of_spaces(void)
{
    VerbaLinea line = line_of(64u);

    mmgr_line_put_columns(&line, "a", 40u);
    mmgr_line_ch(&line, '|');
    TEST_ASSERT_EQUAL_UINT(41u, line.at);
    TEST_ASSERT_EQUAL_CHAR('a', s_out[0]);
    for (embed_word at = 1u; at < 40u; at++)
    {
        TEST_ASSERT_EQUAL_CHAR(' ', s_out[at]);
    }
    TEST_ASSERT_EQUAL_CHAR('|', s_out[40]);
}

void test_put_right_pads_with_spaces_before_the_text(void)
{
    VerbaLinea line = line_of(64u);

    mmgr_line_put_right(&line, "ab", 5u);
    mmgr_line_ch(&line, '|');
    mmgr_line_put_right(&line, "longer", 3u);
    mmgr_line_ch(&line, '|');
    mmgr_line_put_right(&line, "", 2u);
    mmgr_line_finish(&line);
    TEST_ASSERT_EQUAL_STRING("   ab|longer|  ", s_out);
}

void test_put_right_pads_past_one_run_of_spaces(void)
{
    VerbaLinea line = line_of(64u);

    mmgr_line_put_right(&line, "a", 40u);
    TEST_ASSERT_EQUAL_UINT(40u, line.at);
    for (embed_word at = 0u; at < 39u; at++)
    {
        TEST_ASSERT_EQUAL_CHAR(' ', s_out[at]);
    }
    TEST_ASSERT_EQUAL_CHAR('a', s_out[39]);
}

// a writer of one value at a count of places, the shape of mmgr_line_fixed, exponent and general
typedef void (*LineWriter)(VerbaLinea *line, double value, unsigned int places, unsigned int columns, embed_bool plus);

// Each writer caps the places it takes at 18, and so a count past the cap writes what the cap writes
static void capped_like(LineWriter writer, double value, unsigned int past, unsigned int cap, const char *what)
{
    char capped[96];
    char asked[96];
    VerbaLinea at_cap = mmgr_line_over(capped, EMBED_SIZEOF(capped));
    VerbaLinea at_past = mmgr_line_over(asked, EMBED_SIZEOF(asked));

    writer(&at_cap, value, cap, 0u, EMBED_FALSE);
    writer(&at_past, value, past, 0u, EMBED_FALSE);
    TEST_ASSERT_EQUAL_UINT_MESSAGE(mmgr_line_finish(&at_cap), mmgr_line_finish(&at_past), what);
    TEST_ASSERT_EQUAL_STRING_MESSAGE(capped, asked, what);
}

void test_a_count_of_places_past_the_cap_writes_what_the_cap_writes(void)
{
    capped_like(mmgr_line_fixed, 1.0 / 3.0, MMGR_FIXED_MAX_DECIMALS + 7u, MMGR_FIXED_MAX_DECIMALS, "fixed");
    capped_like(mmgr_line_exponent, 1.0 / 3.0, MMGR_G_MAX_SIG + 7u, MMGR_G_MAX_SIG - 1u, "exponent");
    capped_like(mmgr_line_general, 1.0 / 3.0, MMGR_G_MAX_SIG + 7u, MMGR_G_MAX_SIG, "general");
}

void test_fixed_writes_the_decimals_asked_for(void)
{
    VerbaLinea line = line_of(64u);

    mmgr_line_fixed(&line, 3.14159, 2u, 0u, EMBED_FALSE);
    mmgr_line_ch(&line, ' ');
    mmgr_line_fixed(&line, -0.5, 1u, 0u, EMBED_FALSE);
    mmgr_line_ch(&line, ' ');
    mmgr_line_fixed(&line, 7.0, 0u, 0u, EMBED_FALSE);
    mmgr_line_ch(&line, ' ');
    mmgr_line_fixed(&line, 1.0 / 3.0, 15u, 0u, EMBED_FALSE);
    mmgr_line_finish(&line);
    TEST_ASSERT_EQUAL_STRING("3.14 -0.5 7 0.333333333333333", s_out);
}

void test_fixed_rounds_an_exact_tie_to_the_even_digit(void)
{
    VerbaLinea line = line_of(128u);

    mmgr_line_fixed(&line, 0.125, 2u, 0u, EMBED_FALSE);
    mmgr_line_ch(&line, ' ');
    mmgr_line_fixed(&line, -0.125, 2u, 0u, EMBED_FALSE);
    mmgr_line_ch(&line, ' ');
    mmgr_line_fixed(&line, 0.375, 2u, 0u, EMBED_FALSE);
    mmgr_line_ch(&line, ' ');
    mmgr_line_fixed(&line, 2.5, 0u, 0u, EMBED_FALSE);
    mmgr_line_ch(&line, ' ');
    mmgr_line_fixed(&line, 3.5, 0u, 0u, EMBED_FALSE);
    mmgr_line_ch(&line, ' ');
    mmgr_line_fixed(&line, -0.5, 0u, 0u, EMBED_FALSE);
    mmgr_line_ch(&line, ' ');
    mmgr_line_fixed(&line, 9.995, 2u, 0u, EMBED_FALSE);
    mmgr_line_finish(&line);
    TEST_ASSERT_EQUAL_STRING_MESSAGE("0.12 -0.12 0.38 2 4 -0 9.99", s_out, "9.995 is below the half as a double");
}

void test_fixed_rounds_past_a_tie_away_from_it(void)
{
    VerbaLinea line = line_of(64u);

    mmgr_line_fixed(&line, 0.1251, 2u, 0u, EMBED_FALSE);
    mmgr_line_ch(&line, ' ');
    mmgr_line_fixed(&line, 2.5000001, 0u, 0u, EMBED_FALSE);
    mmgr_line_finish(&line);
    TEST_ASSERT_EQUAL_STRING("0.13 3", s_out);
}

void test_fixed_writes_a_plus_sign_where_asked(void)
{
    VerbaLinea line = line_of(64u);

    mmgr_line_fixed(&line, 1.5, 1u, 0u, EMBED_TRUE);
    mmgr_line_ch(&line, ' ');
    mmgr_line_fixed(&line, -1.5, 1u, 0u, EMBED_TRUE);
    mmgr_line_ch(&line, ' ');
    mmgr_line_fixed(&line, -0.0, 1u, 0u, EMBED_TRUE);
    mmgr_line_ch(&line, ' ');
    mmgr_line_fixed(&line, 0.0, 1u, 0u, EMBED_TRUE);
    mmgr_line_finish(&line);
    TEST_ASSERT_EQUAL_STRING("+1.5 -1.5 -0.0 +0.0", s_out);
}

void test_fixed_aligns_right_in_its_columns(void)
{
    VerbaLinea line = line_of(64u);

    mmgr_line_fixed(&line, 1.25, 2u, 8u, EMBED_FALSE);
    mmgr_line_ch(&line, '|');
    mmgr_line_fixed(&line, -1.25, 2u, 8u, EMBED_TRUE);
    mmgr_line_ch(&line, '|');
    mmgr_line_fixed(&line, 12345.5, 1u, 3u, EMBED_FALSE);
    mmgr_line_finish(&line);
    TEST_ASSERT_EQUAL_STRING("    1.25|   -1.25|12345.5", s_out);
}

void test_ratio_writes_the_exact_quotient_rounded_once(void)
{
    // Python's whole numbers give each text: a carry through every nine, ties, both ends of 64 bits, and pairs of a
    // random draw
    static const struct
    {
        embed_bool negative;
        embed_u64 numerator;
        embed_u64 denominator;
        unsigned int places;
        const char *text;
    } rows[] = {
        {EMBED_FALSE, 999996ULL, 1000ULL, 2u, "1000.00"},
        {EMBED_FALSE, 999994ULL, 1000ULL, 2u, "999.99"},
        {EMBED_FALSE, 999995ULL, 1000ULL, 2u, "1000.00"},
        {EMBED_FALSE, 999985ULL, 1000ULL, 2u, "999.98"},
        {EMBED_FALSE, 1ULL, 8ULL, 2u, "0.12"},
        {EMBED_FALSE, 3ULL, 8ULL, 2u, "0.38"},
        {EMBED_FALSE, 5ULL, 2ULL, 0u, "2"},
        {EMBED_FALSE, 7ULL, 2ULL, 0u, "4"},
        {EMBED_FALSE, 1ULL, 2ULL, 0u, "0"},
        {EMBED_FALSE, 3ULL, 2ULL, 0u, "2"},
        {EMBED_TRUE, 4ULL, 100ULL, 1u, "-0.0"},
        {EMBED_TRUE, 5ULL, 100ULL, 1u, "-0.0"},
        {EMBED_TRUE, 15ULL, 100ULL, 1u, "-0.2"},
        {EMBED_TRUE, 0ULL, 7ULL, 3u, "-0.000"},
        {EMBED_FALSE, 0ULL, 1ULL, 0u, "0"},
        {EMBED_FALSE, 18446744073709551615ULL, 1ULL, 18u, "18446744073709551615.000000000000000000"},
        {EMBED_FALSE, 18446744073709551615ULL, 18446744073709551615ULL, 18u, "1.000000000000000000"},
        {EMBED_FALSE, 18446744073709551614ULL, 18446744073709551615ULL, 18u, "1.000000000000000000"},
        {EMBED_FALSE, 1ULL, 18446744073709551615ULL, 18u, "0.000000000000000000"},
        {EMBED_FALSE, 18446744073709551615ULL, 2ULL, 0u, "9223372036854775808"},
        {EMBED_FALSE, 18446744073709551613ULL, 2ULL, 0u, "9223372036854775806"},
        {EMBED_FALSE, 18446744073709551615ULL, 18446744073709551614ULL, 18u, "1.000000000000000000"},
        {EMBED_FALSE, 9223372036854775808ULL, 18446744073709551615ULL, 0u, "1"},
        {EMBED_FALSE, 9223372036854775807ULL, 18446744073709551615ULL, 0u, "0"},
        {EMBED_FALSE, 9223372036854775808ULL, 18446744073709551615ULL, 18u, "0.500000000000000000"},
        {EMBED_TRUE, 18446744073709551615ULL, 3ULL, 17u, "-6148914691236517205.00000000000000000"},
        {EMBED_FALSE, 9223372036854775808ULL, 9223372036854775809ULL, 18u, "1.000000000000000000"},
        {EMBED_FALSE, 1ULL, 2000000000000000000ULL, 18u, "0.000000000000000000"},
        {EMBED_FALSE, 3ULL, 2000000000000000000ULL, 18u, "0.000000000000000002"},
        {EMBED_TRUE, 10706707617772212362ULL, 8770886361146ULL, 0u, "-1220710"},
        {EMBED_TRUE, 10801562234413403773ULL, 2148980539331216ULL, 16u, "-5026.3657751758686384"},
        {EMBED_FALSE, 15192426638009277543ULL, 2434542369453769048ULL, 17u, "6.24036238951058249"},
        {EMBED_FALSE, 18250866066111276916ULL, 50978574653437ULL, 10u, "358010.5208940124"},
        {EMBED_FALSE, 16357883570621015110ULL, 7018820227572ULL, 1u, "2330574.5"},
        {EMBED_TRUE, 5214956267024417014ULL, 65740331568ULL, 0u, "-79326589"},
        {EMBED_FALSE, 4115735743146560322ULL, 8190708621798ULL, 14u, "502488.36006610210126"},
        {EMBED_FALSE, 15987483568954043293ULL, 3327521531273559689ULL, 0u, "5"},
        {EMBED_TRUE, 5090593515984020393ULL, 605936216084773ULL, 2u, "-8401.20"},
        {EMBED_TRUE, 12050111542156235766ULL, 4943587154626ULL, 10u, "-2437523.8395221273"},
        {EMBED_TRUE, 11135066694247656683ULL, 7556233858032059362ULL, 1u, "-1.5"},
        {EMBED_TRUE, 11189731986642061349ULL, 16045532995ULL, 14u, "-697373654.71928726970905"},
        {EMBED_FALSE, 18019059540544566138ULL, 174934726937438ULL, 10u, "103004.4740458464"},
        {EMBED_FALSE, 4980797221551191889ULL, 8336811247958997ULL, 18u, "597.446322509770342417"},
        {EMBED_TRUE, 12431259614380395105ULL, 256932057222660190ULL, 9u, "-48.383451052"},
        {EMBED_FALSE, 13533478697033347423ULL, 1439035223899ULL, 10u, "9404549.9875708442"},
        {EMBED_TRUE, 17223286324161100280ULL, 2066514959257ULL, 8u, "-8334460.02750138"},
        {EMBED_FALSE, 13457712684468599183ULL, 1833564802524836593ULL, 6u, "7.339644"},
        {EMBED_FALSE, 11571764187152711221ULL, 389727250261ULL, 12u, "29691955.539170306478"},
        {EMBED_FALSE, 14183167312899500468ULL, 4660151568753022ULL, 2u, "3043.50"},
        {EMBED_FALSE, 5776367631655951459ULL, 246833321792781ULL, 1u, "23401.9"},
        {EMBED_FALSE, 6615464606136584368ULL, 6111401638ULL, 16u, "1082479110.0297480347011682"},
        {EMBED_TRUE, 7671704935191869219ULL, 893105813580858078ULL, 18u, "-8.589917139193837561"},
        {EMBED_TRUE, 8618690691279105124ULL, 1942691712705496ULL, 8u, "-4436.46855284"},
    };

    for (embed_u32 i = 0; i < (embed_u32)(EMBED_SIZEOF(rows) / EMBED_SIZEOF(rows[0])); i++)
    {
        VerbaLinea line = line_of(64u);

        mmgr_line_ratio(&line, rows[i].negative, rows[i].numerator, rows[i].denominator, rows[i].places, 0u,
                        EMBED_FALSE);
        mmgr_line_finish(&line);
        TEST_ASSERT_EQUAL_STRING(rows[i].text, s_out);
    }
}

void test_ratio_agrees_with_a_division_of_the_scaled_numerator(void)
{
    embed_u64 state = 88172645463325252ULL;

    for (embed_u32 turn = 0; turn < 20000u; turn++)
    {
        VerbaLinea line = line_of(64u);
        embed_u64 scale = 1u;
        embed_u64 read = 0u;

        state ^= state << 13;
        state ^= state >> 7;
        state ^= state << 17;
        // A numerator below 2^32 times 10^9 stays inside 64 bits, and so a plain division is the oracle
        const embed_u64 numerator = state & 0xFFFFFFFFu;
        const embed_u64 denominator = (state >> (32u + (turn % 24u))) + 1u;
        const unsigned int places = turn % 10u;

        for (unsigned int place = 0u; place < places; place++)
        {
            scale *= 10u;
        }
        const embed_u64 rest = (numerator * scale) % denominator;
        embed_u64 want = (numerator * scale) / denominator;

        want += ((rest * 2u > denominator) || ((rest * 2u == denominator) && ((want & 1u) != 0u))) ? 1u : 0u;
        mmgr_line_ratio(&line, EMBED_FALSE, numerator, denominator, places, 0u, EMBED_FALSE);
        const embed_word length = mmgr_line_finish(&line);

        for (embed_word at = 0u; at < length; at++)
        {
            read = (s_out[at] == '.') ? read : ((read * 10u) + (embed_u64)(s_out[at] - '0'));
        }
        TEST_ASSERT_EQUAL_HEX64(want, read);
        TEST_ASSERT_TRUE((places == 0u) || (s_out[length - places - 1u] == '.'));
    }
}

void test_ratio_takes_its_layout_from_fixed(void)
{
    VerbaLinea line = line_of(128u);

    mmgr_line_ratio(&line, EMBED_FALSE, 5u, 4u, 2u, 8u, EMBED_FALSE);
    mmgr_line_ch(&line, '|');
    mmgr_line_ratio(&line, EMBED_TRUE, 5u, 4u, 2u, 8u, EMBED_TRUE);
    mmgr_line_ch(&line, '|');
    mmgr_line_ratio(&line, EMBED_FALSE, 5u, 4u, 2u, 8u, EMBED_TRUE);
    mmgr_line_ch(&line, '|');
    mmgr_line_ratio(&line, EMBED_FALSE, 24691u, 2u, 1u, 3u, EMBED_FALSE);
    mmgr_line_finish(&line);
    TEST_ASSERT_EQUAL_STRING("    1.25|   -1.25|   +1.25|12345.5", s_out);
}

void test_ratio_clamps_its_places_as_fixed_does(void)
{
    VerbaLinea line = line_of(64u);

    mmgr_line_ratio(&line, EMBED_FALSE, 1u, 3u, MMGR_FIXED_MAX_DECIMALS + 7u, 0u, EMBED_FALSE);
    mmgr_line_finish(&line);
    TEST_ASSERT_EQUAL_STRING("0.333333333333333333", s_out);
}

// What fixed writes for the double at the same layout
static void ratio_like_fixed(embed_bool negative, embed_u64 numerator, double value, embed_bool plus)
{
    char fixed[64];
    VerbaLinea want = mmgr_line_over(fixed, EMBED_SIZEOF(fixed));
    VerbaLinea line = line_of(64u);

    mmgr_line_fixed(&want, value, 2u, 9u, plus);
    mmgr_line_ratio(&line, negative, numerator, 0u, 2u, 9u, plus);
    TEST_ASSERT_EQUAL_UINT(mmgr_line_finish(&want), mmgr_line_finish(&line));
    TEST_ASSERT_EQUAL_STRING(fixed, s_out);
}

void test_ratio_over_zero_writes_what_fixed_writes_for_an_infinity_or_a_nan(void)
{
    ratio_like_fixed(EMBED_FALSE, 1u, INFINITY, EMBED_FALSE);
    ratio_like_fixed(EMBED_FALSE, 1u, INFINITY, EMBED_TRUE);
    ratio_like_fixed(EMBED_TRUE, 7u, -INFINITY, EMBED_TRUE);
    ratio_like_fixed(EMBED_FALSE, 0u, fabs((double)NAN), EMBED_FALSE);
    ratio_like_fixed(EMBED_TRUE, 0u, fabs((double)NAN), EMBED_FALSE);
}

void test_exponent_writes_one_digit_a_point_and_a_power(void)
{
    VerbaLinea line = line_of(128u);

    mmgr_line_exponent(&line, 1234.5678, 3u, 0u, EMBED_FALSE);
    mmgr_line_ch(&line, ' ');
    mmgr_line_exponent(&line, -0.000123456, 2u, 0u, EMBED_FALSE);
    mmgr_line_ch(&line, ' ');
    mmgr_line_exponent(&line, 7.0, 0u, 0u, EMBED_FALSE);
    mmgr_line_ch(&line, ' ');
    mmgr_line_exponent(&line, 1e300, 1u, 0u, EMBED_FALSE);
    mmgr_line_ch(&line, ' ');
    mmgr_line_exponent(&line, 0.0, 3u, 0u, EMBED_FALSE);
    mmgr_line_finish(&line);
    TEST_ASSERT_EQUAL_STRING("1.235e+03 -1.23e-04 7e+00 1.0e+300 0.000e+00", s_out);
}

void test_exponent_carries_a_round_into_the_power(void)
{
    VerbaLinea line = line_of(64u);

    mmgr_line_exponent(&line, 9.9996, 3u, 0u, EMBED_FALSE);
    mmgr_line_ch(&line, ' ');
    mmgr_line_exponent(&line, 95.0, 0u, 0u, EMBED_FALSE);
    mmgr_line_finish(&line);
    TEST_ASSERT_EQUAL_STRING("1.000e+01 1e+02", s_out);
}

void test_exponent_rounds_an_exact_tie_to_the_even_digit(void)
{
    VerbaLinea line = line_of(128u);

    mmgr_line_exponent(&line, 15.0, 0u, 0u, EMBED_FALSE);
    mmgr_line_ch(&line, ' ');
    mmgr_line_exponent(&line, 25.0, 0u, 0u, EMBED_FALSE);
    mmgr_line_ch(&line, ' ');
    mmgr_line_exponent(&line, 105.0, 1u, 0u, EMBED_FALSE);
    mmgr_line_ch(&line, ' ');
    mmgr_line_exponent(&line, 0.125, 1u, 0u, EMBED_FALSE);
    mmgr_line_ch(&line, ' ');
    mmgr_line_exponent(&line, -48828125.0, 6u, 0u, EMBED_FALSE);
    mmgr_line_finish(&line);
    TEST_ASSERT_EQUAL_STRING("2e+01 2e+01 1.0e+02 1.2e-01 -4.882812e+07", s_out);
}

void test_exponent_aligns_right_and_writes_a_plus_sign_where_asked(void)
{
    VerbaLinea line = line_of(64u);

    mmgr_line_exponent(&line, 1.5, 3u, 11u, EMBED_FALSE);
    mmgr_line_ch(&line, '|');
    mmgr_line_exponent(&line, 1.5, 1u, 0u, EMBED_TRUE);
    mmgr_line_finish(&line);
    TEST_ASSERT_EQUAL_STRING("  1.500e+00|+1.5e+00", s_out);
}

void test_general_picks_the_form_and_drops_its_zeros(void)
{
    VerbaLinea line = line_of(128u);

    mmgr_line_general(&line, 0.5, 4u, 0u, EMBED_FALSE);
    mmgr_line_ch(&line, ' ');
    mmgr_line_general(&line, 1234.5, 4u, 0u, EMBED_FALSE);
    mmgr_line_ch(&line, ' ');
    mmgr_line_general(&line, 12345.0, 4u, 0u, EMBED_FALSE);
    mmgr_line_ch(&line, ' ');
    mmgr_line_general(&line, 0.0001, 4u, 0u, EMBED_FALSE);
    mmgr_line_ch(&line, ' ');
    mmgr_line_general(&line, 0.00001234, 4u, 0u, EMBED_FALSE);
    mmgr_line_ch(&line, ' ');
    mmgr_line_general(&line, 100.0, 4u, 0u, EMBED_FALSE);
    mmgr_line_ch(&line, ' ');
    mmgr_line_general(&line, -0.0, 4u, 0u, EMBED_FALSE);
    mmgr_line_finish(&line);
    TEST_ASSERT_EQUAL_STRING("0.5 1234 1.234e+04 0.0001 1.234e-05 100 -0", s_out);
}

void test_general_aligns_right_and_takes_one_digit_for_none(void)
{
    VerbaLinea line = line_of(64u);

    mmgr_line_general(&line, 2.5, 0u, 6u, EMBED_FALSE);
    mmgr_line_ch(&line, '|');
    mmgr_line_general(&line, 3.5, 1u, 0u, EMBED_TRUE);
    mmgr_line_finish(&line);
    TEST_ASSERT_EQUAL_STRING("     2|+4", s_out);
}

void test_exponent_of_a_power_of_no_tie_rounds_to_the_nearest(void)
{
    VerbaLinea line = line_of(64u);

    mmgr_line_exponent(&line, 13.0, 0u, 0u, EMBED_FALSE);
    mmgr_line_finish(&line);
    TEST_ASSERT_EQUAL_STRING("1e+01", s_out);
}

void test_exponent_and_general_write_a_subnormal(void)
{
    VerbaLinea line = line_of(64u);

    mmgr_line_exponent(&line, 5e-324, 2u, 0u, EMBED_FALSE);
    mmgr_line_ch(&line, ' ');
    mmgr_line_general(&line, 5e-324, 3u, 0u, EMBED_FALSE);
    mmgr_line_finish(&line);
    TEST_ASSERT_EQUAL_STRING("4.94e-324 4.94e-324", s_out);
}

void test_general_writes_one_digit_in_exponent_form_and_a_fraction_in_plain_form(void)
{
    VerbaLinea line = line_of(64u);

    mmgr_line_general(&line, 1e20, 4u, 0u, EMBED_FALSE);
    mmgr_line_ch(&line, ' ');
    mmgr_line_general(&line, 12.5, 4u, 0u, EMBED_FALSE);
    mmgr_line_finish(&line);
    TEST_ASSERT_EQUAL_STRING("1e+20 12.5", s_out);
}

void test_fixed_exponent_and_general_write_an_infinity_as_fixed_writes_it(void)
{
    VerbaLinea line = line_of(64u);

    mmgr_line_fixed(&line, INFINITY, 2u, 0u, EMBED_FALSE);
    mmgr_line_ch(&line, ' ');
    mmgr_line_exponent(&line, -INFINITY, 2u, 0u, EMBED_FALSE);
    mmgr_line_ch(&line, ' ');
    mmgr_line_general(&line, INFINITY, 4u, 0u, EMBED_TRUE);
    mmgr_line_finish(&line);
    TEST_ASSERT_EQUAL_STRING("inf -inf inf", s_out);
}

void test_exponent_and_general_write_a_nan_as_fixed_writes_it(void)
{
    VerbaLinea line = line_of(64u);

    mmgr_line_exponent(&line, NAN, 2u, 0u, EMBED_FALSE);
    mmgr_line_finish(&line);
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr(s_out, "nan"), "the exponent form writes a nan as fixed writes it");
    line = line_of(64u);
    mmgr_line_general(&line, NAN, 4u, 0u, EMBED_FALSE);
    mmgr_line_finish(&line);
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr(s_out, "nan"), "the general form writes a nan as fixed writes it");
}

void test_ch_writes_one_character(void)
{
    VerbaLinea line = line_of(4u);

    mmgr_line_ch(&line, 'q');
    TEST_ASSERT_EQUAL_UINT(1u, mmgr_line_finish(&line));
    TEST_ASSERT_EQUAL_STRING("q", s_out);
}

void test_decimal_pads_with_zeros_to_its_fewest_digits(void)
{
    VerbaLinea line = line_of(64u);

    mmgr_line_decimal(&line, 42u, 5u);
    mmgr_line_ch(&line, ' ');
    mmgr_line_decimal(&line, 0u, 1u);
    mmgr_line_ch(&line, ' ');
    mmgr_line_decimal(&line, (~(embed_u64)0u), 1u);
    mmgr_line_finish(&line);
    TEST_ASSERT_EQUAL_STRING("00042 0 18446744073709551615", s_out);
}

void test_decimal_holds_its_fewest_digits_at_255(void)
{
    VerbaLinea line = line_of(300u);

    mmgr_line_decimal(&line, 7u, 300u);
    TEST_ASSERT_EQUAL_UINT(255u, line.at);
    TEST_ASSERT_EQUAL_CHAR('0', s_out[0]);
    TEST_ASSERT_EQUAL_CHAR('7', s_out[254]);
}

void test_decimal_columns_aligns_right_with_spaces(void)
{
    VerbaLinea line = line_of(64u);

    mmgr_line_decimal_columns(&line, 42u, 5u);
    mmgr_line_ch(&line, '|');
    mmgr_line_decimal_columns(&line, 123456u, 3u);
    mmgr_line_finish(&line);
    TEST_ASSERT_EQUAL_STRING("   42|123456", s_out);
}

void test_decimal_columns_holds_its_columns_at_255(void)
{
    VerbaLinea line = line_of(300u);

    mmgr_line_decimal_columns(&line, 9u, 1000u);
    TEST_ASSERT_EQUAL_UINT(255u, line.at);
    TEST_ASSERT_EQUAL_CHAR(' ', s_out[0]);
    TEST_ASSERT_EQUAL_CHAR('9', s_out[254]);
}

void test_decimal_signed_writes_the_sign_and_the_magnitude(void)
{
    VerbaLinea line = line_of(64u);

    mmgr_line_decimal_signed(&line, -42);
    mmgr_line_ch(&line, ' ');
    mmgr_line_decimal_signed(&line, 17);
    mmgr_line_ch(&line, ' ');
    mmgr_line_decimal_signed(&line, ((embed_i64)(-9223372036854775807LL - 1)));
    mmgr_line_finish(&line);
    TEST_ASSERT_EQUAL_STRING("-42 17 -9223372036854775808", s_out);
}

void test_hex_writes_lower_case_padded_to_its_fewest_digits(void)
{
    VerbaLinea line = line_of(64u);

    mmgr_line_hex(&line, 255u, 4u);
    mmgr_line_ch(&line, ' ');
    mmgr_line_hex(&line, 0xDEADBEEFu, 1u);
    mmgr_line_ch(&line, ' ');
    mmgr_line_hex(&line, 0u, 1u);
    mmgr_line_finish(&line);
    TEST_ASSERT_EQUAL_STRING("00ff deadbeef 0", s_out);
}

void test_a_number_that_does_not_fit_fills_the_line(void)
{
    VerbaLinea line = line_of(4u);

    mmgr_line_decimal(&line, 12345u, 1u);
    TEST_ASSERT_FALSE(mmgr_line_ok(&line));
}

void test_a_put_stops_where_the_flush_refuses(void)
{
    VerbaLinea line = {s_out, 4u, 0u, line_refused, EMBED_NULL, 0u};

    TEST_ASSERT_EQUAL_UINT(3u, mmgr_line_put_n(&line, "abcdefgh", 8u));
}

void test_a_put_on_a_line_with_no_room_left_takes_nothing(void)
{
    VerbaLinea line = line_of(4u);

    mmgr_line_put(&line, "abcdefgh");
    TEST_ASSERT_EQUAL_UINT(0u, mmgr_line_put(&line, "x"));

    VerbaLinea none = line_of(0u);

    TEST_ASSERT_EQUAL_UINT(0u, mmgr_line_put(&none, "x"));
}

void test_flush_on_a_line_with_no_flush_refuses(void)
{
    VerbaLinea line = line_of(16u);

    mmgr_line_put(&line, "abc");
    TEST_ASSERT_FALSE(mmgr_line_flush(&line));
    TEST_ASSERT_EQUAL_UINT_MESSAGE(3u, line.at, "a refused flush leaves a line with no flush as it was");
}

void test_flush_passes_what_the_line_holds_and_empties_it(void)
{
    VerbaLinea line = {s_out, 16u, 0u, line_passed, EMBED_NULL, 0u};

    mmgr_line_put(&line, "abc");
    TEST_ASSERT_TRUE(mmgr_line_flush(&line));
    TEST_ASSERT_EQUAL_UINT(0u, line.at);
    TEST_ASSERT_EQUAL_UINT(3u, line.flushed);
    TEST_ASSERT_EQUAL_UINT(3u, s_passed_size);
    TEST_ASSERT_EQUAL_STRING_LEN("abc", s_passed, 3u);
}

void test_flush_on_a_full_line_refuses(void)
{
    VerbaLinea line = {s_out, 4u, 4u, line_passed, EMBED_NULL, 0u};

    TEST_ASSERT_FALSE(mmgr_line_flush(&line));
    TEST_ASSERT_EQUAL_UINT(0u, s_passed_size);
}

void test_a_line_with_a_flush_passes_a_long_text_on_as_it_fills(void)
{
    VerbaLinea line = {s_out, 8u, 0u, line_passed, EMBED_NULL, 0u};
    const char *const text = "a text far longer than the eight bytes the line holds";

    mmgr_line_put(&line, text);
    TEST_ASSERT_TRUE(mmgr_line_ok(&line));
    TEST_ASSERT_TRUE(mmgr_line_flush(&line));
    TEST_ASSERT_EQUAL_UINT(53u, s_passed_size);
    TEST_ASSERT_EQUAL_UINT(53u, line.flushed);
    TEST_ASSERT_EQUAL_STRING_LEN(text, s_passed, 53u);
}

void test_numbers_and_padding_cross_a_flush(void)
{
    VerbaLinea line = {s_out, 4u, 0u, line_passed, EMBED_NULL, 0u};

    mmgr_line_decimal(&line, 1234567u, 1u);
    mmgr_line_put_columns(&line, "x", 6u);
    mmgr_line_hex(&line, 0xABCDEFu, 8u);
    TEST_ASSERT_TRUE(mmgr_line_flush(&line));
    TEST_ASSERT_EQUAL_UINT(21u, s_passed_size);
    TEST_ASSERT_EQUAL_STRING_LEN("1234567x     00abcdef", s_passed, 21u);
}

void test_a_line_of_one_byte_with_a_flush_fills_rather_than_handing_nothing_on(void)
{
    VerbaLinea line = {s_out, 1u, 0u, line_passed, EMBED_NULL, 0u};

    mmgr_line_put(&line, "a");
    TEST_ASSERT_FALSE(mmgr_line_ok(&line));
    TEST_ASSERT_EQUAL_UINT(0u, s_passed_size);
}

void test_a_refusing_flush_leaves_the_line_full(void)
{
    VerbaLinea line = {s_out, 4u, 0u, line_refused, EMBED_NULL, 0u};

    mmgr_line_put(&line, "more than four");
    TEST_ASSERT_FALSE(mmgr_line_ok(&line));
    TEST_ASSERT_EQUAL_UINT(0u, mmgr_line_finish(&line));
}

void test_a_write_answers_the_bytes_the_line_took(void)
{
    VerbaLinea line = line_of(8u);

    TEST_ASSERT_EQUAL_UINT(2u, mmgr_line_put_n(&line, "ab", 2u));
    TEST_ASSERT_EQUAL_UINT(1u, mmgr_line_put(&line, "c"));
    TEST_ASSERT_EQUAL_UINT(1u, mmgr_line_put_max(&line, "de", 1u));
    TEST_ASSERT_EQUAL_UINT(0u, mmgr_line_put(&line, ""));
    TEST_ASSERT_EQUAL_UINT_MESSAGE(3u, mmgr_line_put_n(&line, "wxyz", 4u), "the three bytes left of the room");
    TEST_ASSERT_EQUAL_UINT_MESSAGE(0u, mmgr_line_put(&line, "more"), "a full line takes none");
    TEST_ASSERT_EQUAL_STRING("abcdwxy", s_out);
}

void test_a_caller_offsets_by_the_answer_and_rereads_a_chunk_into_the_same_room(void)
{
    const char *const text = "0123456789abcdef";
    const embed_word length = 16u;
    VerbaLinea line = line_of(8u);
    embed_word done = 0u;

    while (done < length)
    {
        done += mmgr_line_put_n(&line, text + done, length - done);
        for (embed_word at = 0u; s_out[at] != '\0'; at++)
        {
            s_passed[s_passed_size] = s_out[at];
            s_passed_size += 1u;
        }
        line.at = 0u;
    }
    TEST_ASSERT_EQUAL_UINT(length, s_passed_size);
    TEST_ASSERT_EQUAL_STRING_LEN(text, s_passed, length);
}

void test_a_refused_flush_answers_the_bytes_the_line_holds(void)
{
    VerbaLinea line = {s_out, 4u, 0u, line_refused, EMBED_NULL, 0u};

    TEST_ASSERT_EQUAL_UINT(3u, mmgr_line_put(&line, "more than four"));
    TEST_ASSERT_EQUAL_STRING("mor", s_out);
}

void test_a_flush_takes_the_whole_of_a_text_and_answers_all_of_it(void)
{
    VerbaLinea line = {s_out, 8u, 0u, line_passed, EMBED_NULL, 0u};

    TEST_ASSERT_EQUAL_UINT(53u, mmgr_line_put(&line, "a text far longer than the eight bytes the line holds"));
    TEST_ASSERT_TRUE(mmgr_line_ok(&line));
}

void test_every_write_leaves_the_line_terminated(void)
{
    VerbaLinea line = line_of(32u);

    mmgr_line_put(&line, "ab");
    TEST_ASSERT_EQUAL_STRING("ab", s_out);
    mmgr_line_put_n(&line, "cdef", 1u);
    TEST_ASSERT_EQUAL_STRING("abc", s_out);
    mmgr_line_ch(&line, 'd');
    TEST_ASSERT_EQUAL_STRING("abcd", s_out);
    mmgr_line_decimal(&line, 5u, 1u);
    TEST_ASSERT_EQUAL_STRING("abcd5", s_out);
    mmgr_line_hex(&line, 15u, 1u);
    TEST_ASSERT_EQUAL_STRING("abcd5f", s_out);
    mmgr_line_decimal_signed(&line, -1);
    TEST_ASSERT_EQUAL_STRING("abcd5f-1", s_out);
    mmgr_line_put_columns(&line, "x", 2u);
    TEST_ASSERT_EQUAL_STRING("abcd5f-1x ", s_out);
    mmgr_line_decimal_columns(&line, 7u, 2u);
    TEST_ASSERT_EQUAL_STRING("abcd5f-1x  7", s_out);
    mmgr_line_put_max(&line, "yz", 1u);
    TEST_ASSERT_EQUAL_STRING("abcd5f-1x  7y", s_out);
}

void test_a_write_of_nothing_terminates_the_line(void)
{
    VerbaLinea line = line_of(8u);

    mmgr_line_put_n(&line, "x", 0u);
    TEST_ASSERT_EQUAL_STRING("", s_out);
    s_out[0] = 0x7F;
    mmgr_line_put(&line, "");
    TEST_ASSERT_EQUAL_STRING("", s_out);
}

void test_a_text_that_fills_the_room_exactly_is_terminated_inside_the_line(void)
{
    VerbaLinea line = line_of(8u);

    mmgr_line_put(&line, "1234567");
    TEST_ASSERT_TRUE(mmgr_line_ok(&line));
    TEST_ASSERT_EQUAL_STRING("1234567", s_out);
    TEST_ASSERT_EQUAL_CHAR(0x7F, s_out[8]);
}

void test_a_text_past_the_room_retains_what_fits_terminated(void)
{
    VerbaLinea line = line_of(8u);

    mmgr_line_put(&line, "abc");
    mmgr_line_put(&line, "defghij");
    TEST_ASSERT_EQUAL_STRING("abcdefg", s_out);
    TEST_ASSERT_EQUAL_CHAR(0x7F, s_out[8]);
    TEST_ASSERT_FALSE_MESSAGE(mmgr_line_ok(&line), "a truncated line reads as full");
    TEST_ASSERT_EQUAL_UINT(8u, line.at);
    TEST_ASSERT_EQUAL_UINT_MESSAGE(0u, mmgr_line_finish(&line), "a truncated line finishes at no length");
    TEST_ASSERT_EQUAL_STRING_MESSAGE("abcdefg", s_out, "and its finish leaves it as it was");
}

void test_bytes_past_the_room_retain_what_fits_terminated(void)
{
    VerbaLinea line = line_of(8u);

    mmgr_line_put_n(&line, "abcdefghij", 10u);
    TEST_ASSERT_EQUAL_STRING("abcdefg", s_out);
    TEST_ASSERT_EQUAL_CHAR(0x7F, s_out[8]);
    TEST_ASSERT_FALSE(mmgr_line_ok(&line));
}

void test_a_number_past_the_room_retains_what_fits_terminated(void)
{
    VerbaLinea line = line_of(4u);

    mmgr_line_decimal(&line, 12345u, 1u);
    TEST_ASSERT_EQUAL_STRING("123", s_out);
    TEST_ASSERT_EQUAL_CHAR(0x7F, s_out[4]);
    TEST_ASSERT_FALSE(mmgr_line_ok(&line));
}

void test_a_full_line_stays_as_it_filled(void)
{
    VerbaLinea line = line_of(4u);

    mmgr_line_put(&line, "toolong");
    mmgr_line_ch(&line, 'x');
    mmgr_line_decimal(&line, 7u, 1u);
    mmgr_line_put_n(&line, "yz", 2u);
    TEST_ASSERT_EQUAL_STRING("too", s_out);
    TEST_ASSERT_EQUAL_UINT(4u, line.at);
}

void test_a_line_of_one_byte_holds_the_terminator_alone(void)
{
    VerbaLinea line = line_of(1u);

    mmgr_line_put(&line, "a");
    TEST_ASSERT_EQUAL_CHAR('\0', s_out[0]);
    TEST_ASSERT_EQUAL_CHAR(0x7F, s_out[1]);
    TEST_ASSERT_FALSE(mmgr_line_ok(&line));
}

void test_a_line_of_no_bytes_stores_nothing(void)
{
    VerbaLinea line = {EMBED_NULL, 0u, 0u, EMBED_NULL, EMBED_NULL, 0u};

    mmgr_line_put(&line, "a");
    mmgr_line_put_n(&line, "b", 1u);
    mmgr_line_ch(&line, 'c');
    mmgr_line_decimal(&line, 7u, 1u);
    TEST_ASSERT_FALSE(mmgr_line_ok(&line));
    TEST_ASSERT_EQUAL_UINT(0u, line.at);
}

void test_a_line_with_a_flush_stays_terminated_as_it_passes_on(void)
{
    VerbaLinea line = {s_out, 8u, 0u, line_passed, EMBED_NULL, 0u};

    mmgr_line_put(&line, "a text far longer than the eight bytes the line holds");
    TEST_ASSERT_TRUE(mmgr_line_ok(&line));
    TEST_ASSERT_EQUAL_CHAR('\0', s_out[line.at]);
    TEST_ASSERT_TRUE(mmgr_line_flush(&line));
    TEST_ASSERT_EQUAL_UINT(0u, line.at);
    TEST_ASSERT_EQUAL_STRING_MESSAGE("", s_out, "a line flushed empty reads as empty");
}

void test_a_refusing_flush_leaves_the_line_terminated(void)
{
    VerbaLinea line = {s_out, 4u, 0u, line_refused, EMBED_NULL, 0u};

    mmgr_line_put(&line, "more than four");
    TEST_ASSERT_EQUAL_STRING("mor", s_out);
    TEST_ASSERT_EQUAL_CHAR(0x7F, s_out[4]);
    TEST_ASSERT_FALSE(mmgr_line_ok(&line));
}

// Whether capacity bytes of s_out hold a terminator and the byte past them is as setUp left it
static int line_terminated_within(embed_word capacity)
{
    int terminated = 0;

    for (embed_word at = 0u; (at < capacity) && !terminated; at++)
    {
        terminated = (s_out[at] == '\0');
    }
    return terminated && (s_out[capacity] == 0x7F);
}

// The entry of the place named written over the line, twice, with more than any line below holds
static void line_entry_written(VerbaLinea *line, unsigned int place)
{
    static const char s_long[] = "a text longer than the max bytes any line below holds";

    for (unsigned int round = 0u; round < 2u; round++)
    {
        switch (place)
        {
        case 0u:
            mmgr_line_put(line, s_long);
            break;
        case 1u:
            mmgr_line_put_n(line, s_long, EMBED_SIZEOF(s_long) - 1u);
            break;
        case 2u:
            mmgr_line_put_max(line, s_long, EMBED_SIZEOF(s_long));
            break;
        case 3u:
            mmgr_line_put_columns(line, s_long, 80u);
            break;
        case 4u:
            mmgr_line_decimal(line, (~(embed_u64)0u), 40u);
            break;
        case 5u:
            mmgr_line_decimal_columns(line, (~(embed_u64)0u), 40u);
            break;
        case 6u:
            mmgr_line_decimal_signed(line, ((embed_i64)(-9223372036854775807LL - 1)));
            break;
        case 7u:
            mmgr_line_hex(line, (~(embed_u64)0u), 40u);
            break;
        default:
            for (unsigned int count = 0u; count < 40u; count++)
            {
                mmgr_line_ch(line, 'x');
            }
            break;
        }
    }
}

void test_no_entry_leaves_a_line_of_any_capacity_unterminated(void)
{
    for (embed_word capacity = 1u; capacity <= 32u; capacity++)
    {
        for (unsigned int place = 0u; place < 9u; place++)
        {
            setUp();
            VerbaLinea line = line_of(capacity);

            line_entry_written(&line, place);
            TEST_ASSERT_TRUE_MESSAGE(line_terminated_within(capacity),
                                     "a line holds a terminator inside its capacity and stores nothing past it");
        }
    }
}

void test_a_line_over_a_buffer_writes_into_it(void)
{
    char out[8] = "";
    VerbaLinea line = mmgr_line_over(out, EMBED_SIZEOF(out));

    TEST_ASSERT_EQUAL_UINT(EMBED_SIZEOF(out), line.capacity);
    TEST_ASSERT_EQUAL_UINT(3u, mmgr_line_put(&line, "abc"));
    TEST_ASSERT_EQUAL_UINT(3u, mmgr_line_finish(&line));
    TEST_ASSERT_EQUAL_STRING("abc", out);
}

void test_a_line_over_no_buffer_has_no_capacity_and_stores_nothing(void)
{
    VerbaLinea line = mmgr_line_over(EMBED_NULL, 64u);

    TEST_ASSERT_EQUAL_UINT(0u, line.capacity);
    TEST_ASSERT_EQUAL_UINT(0u, mmgr_line_put(&line, "abc"));
    mmgr_line_ch(&line, 'x');
    mmgr_line_decimal(&line, 7u, 1u);
    TEST_ASSERT_EQUAL_UINT(0u, mmgr_line_finish(&line));
}

void test_a_full_line_at_the_end_of_a_page_stores_nothing_past_it(void)
{
    if (!mmgr_guard_available())
    {
        TEST_IGNORE_MESSAGE("no guard page on this host");
    }
    char *const out = (char *)mmgr_guard_run() + mmgr_guard_page_size() - 8u;
    VerbaLinea line = {out, 8u, 0u, EMBED_NULL, EMBED_NULL, 0u};

    mmgr_line_put(&line, "far past the eight bytes the end of the page holds");
    mmgr_line_ch(&line, 'x');
    mmgr_line_decimal(&line, 7u, 1u);
    TEST_ASSERT_EQUAL_UINT(0u, mmgr_line_finish(&line));
    TEST_ASSERT_EQUAL_CHAR('\0', out[7]);
    TEST_ASSERT_EQUAL_STRING("far pas", out);
}
