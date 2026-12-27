// #######################################################################
// ###                                                                 ###
// ###           Host Unit Tests - z80/lib and LS (no CP/M calls)      ###
// ###                                                                 ###
// #######################################################################
// Built with the PC compiler (w64devkit g++), links the Z80 side's files
// that make no CP/M calls: z80/lib/syspropnum.c, dirsort.c, dirline.c,
// dirname.c, match.c, z80/ls/layout.c, z80/ls/args.c (CP/M side: print.c, main.c, dirscan.c,
// sysprop.c, work.c are checked on the board).
// Exit code = number of failed checks.
#include "dir.h"
#include "ls.h"
#include "sysprop.h"
#include "testlib.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/************************************************************************/
/* Definitions                                                          */
/************************************************************************/
#define TEST_NONE               999			// "not a number" for sysprop_parse
#define TEST_SORT_COUNT         40			// entries of the shuffled sort
#define TEST_SEED               7			// fixed shuffle

/************************************************************************/
/* SRAM                                                                 */
/************************************************************************/
static struct dir_entry g_test_v[TEST_SORT_COUNT];	// entries under test
static struct dir_entry g_test_ref[TEST_SORT_COUNT];	// the reference order

/************************************************************************/
/* Prototypes                                                           */
/************************************************************************/

/**
 * Runs all checks.
 *
 * @return Number of failed checks.
 */
int main();

/**
 * Fills an entry.
 *
 * @param e (O) Entry.
 * @param user (I) User 0-15.
 * @param name (I) 11 characters, name and type blank padded.
 * @param attr (I) DIR_ATTR_* bits.
 * @param records (I) Records.
 */
static void _test_entry(struct dir_entry* e, uint8_t user, const char* name, uint8_t attr, uint16_t records);

/**
 * Tells whether an entry holds the given user and name.
 *
 * @param e (I) Entry.
 * @param user (I) User.
 * @param name (I) 11 characters.
 * @return 1 if so.
 */
static int _test_is(const struct dir_entry* e, uint8_t user, const char* name);

/**
 * The reference order for qsort: user, then the name bytes.
 *
 * @param a (I) Entry.
 * @param b (I) Entry.
 * @return <0, 0, >0.
 */
static int _test_ref_cmp(const void* a, const void* b);

/**
 * Lays out one entry and compares the line.
 *
 * @param name (I) 11 characters.
 * @param attr (I) DIR_ATTR_* bits.
 * @param records (I) Records.
 * @param width (I) Width.
 * @param want (I) Expected line.
 * @param check (I) Name of the check.
 */
static void _test_line(const char* name, uint8_t attr, uint16_t records, uint8_t width, const char* want, const char* check);

/**
 * Parses a tail and compares the result.
 *
 * @param tail (I) The tail.
 * @param drive (I) Expected drive or LS_SAME.
 * @param user (I) Expected user or LS_SAME.
 * @param pattern (I) Expected 11 pattern bytes.
 * @param check (I) Name of the check.
 */
static void _test_args(const char* tail, uint8_t drive, uint8_t user, const char* pattern, const char* check);

/************************************************************************/
/* Public                                                               */
/************************************************************************/

// Runs all checks.
int main() {
    // 1. sysprop_parse: 1-3 digits, at most 255, nothing else
    test_check(sysprop_parse("80",TEST_NONE)==80,"num_80");
    test_check(sysprop_parse("080",TEST_NONE)==80,"num_080");
    test_check(sysprop_parse("0",TEST_NONE)==0,"num_0");
    test_check(sysprop_parse("255",TEST_NONE)==255,"num_255");
    test_check(sysprop_parse("",TEST_NONE)==TEST_NONE,"num_empty");
    test_check(sysprop_parse("8O",TEST_NONE)==TEST_NONE,"num_letter");
    test_check(sysprop_parse(" 8",TEST_NONE)==TEST_NONE,"num_lead_blank");
    test_check(sysprop_parse("8 ",TEST_NONE)==TEST_NONE,"num_trail_blank");
    test_check(sysprop_parse("256",TEST_NONE)==TEST_NONE,"num_256");
    test_check(sysprop_parse("1234",TEST_NONE)==TEST_NONE,"num_4_digits");
    test_check(sysprop_parse("-1",TEST_NONE)==TEST_NONE,"num_minus");

    // 2. dir_sort: empty, one, user before name, AB before ABC
    dir_sort(g_test_v,0);
    _test_entry(&g_test_v[0],3,"ONLY    TXT",0,1);
    dir_sort(g_test_v,1);
    test_check(_test_is(&g_test_v[0],3,"ONLY    TXT"),"sort_one");
    _test_entry(&g_test_v[0],1,"AAA     TXT",0,1);
    _test_entry(&g_test_v[1],0,"ZZZ     TXT",0,1);
    _test_entry(&g_test_v[2],0,"ABC     COM",0,1);
    _test_entry(&g_test_v[3],0,"AB      COM",0,1);
    dir_sort(g_test_v,4);
    test_check(_test_is(&g_test_v[0],0,"AB      COM")&&_test_is(&g_test_v[1],0,"ABC     COM")
        &&_test_is(&g_test_v[2],0,"ZZZ     TXT")&&_test_is(&g_test_v[3],1,"AAA     TXT"),"sort_user_then_name");

    // 3. dir_sort: 40 shuffled entries come out as the reference sort
    for (uint8_t i=0;i<TEST_SORT_COUNT;i++) {
        char name[DIR_NAME_LEN+1];
        snprintf(name,sizeof(name),"F%02u     %s",(unsigned)(i%20),(i&1)?"COM":"TXT");
        _test_entry(&g_test_ref[i],(uint8_t)(i%3),name,0,i);
    }
    memcpy(g_test_v,g_test_ref,sizeof(g_test_v));
    srand(TEST_SEED);
    for (uint8_t i=TEST_SORT_COUNT-1;i>0;i--) {
        uint8_t j=(uint8_t)(rand()%(i+1));
        struct dir_entry t=g_test_v[i];
        g_test_v[i]=g_test_v[j];
        g_test_v[j]=t;
    }
    qsort(g_test_ref,TEST_SORT_COUNT,sizeof(struct dir_entry),_test_ref_cmp);
    dir_sort(g_test_v,TEST_SORT_COUNT);
    int same=1;
    for (uint8_t i=0;i<TEST_SORT_COUNT;i++) {
        same=same&&_test_is(&g_test_v[i],g_test_ref[i].user,g_test_ref[i].name);
    }
    test_check(same,"sort_40_shuffled");

    // 4. dir_fold: three extents out of order, two users with one name
    _test_entry(&g_test_v[0],0,"BIG     DAT",0,4);
    _test_entry(&g_test_v[1],3,"BIG     DAT",0,7);
    _test_entry(&g_test_v[2],0,"BIG     DAT",DIR_ATTR_RO,256);
    _test_entry(&g_test_v[3],0,"A       TXT",0,2);
    _test_entry(&g_test_v[4],0,"BIG     DAT",DIR_ATTR_SYS,256);
    dir_sort(g_test_v,5);
    uint16_t n=dir_fold(g_test_v,5);
    test_check(n==3,"fold_count");
    test_check(_test_is(&g_test_v[0],0,"A       TXT")&&g_test_v[0].records==2,"fold_single");
    test_check(_test_is(&g_test_v[1],0,"BIG     DAT")&&g_test_v[1].records==516,"fold_records");
    test_check(g_test_v[1].attr==(DIR_ATTR_RO|DIR_ATTR_SYS),"fold_attr");
    test_check(_test_is(&g_test_v[2],3,"BIG     DAT")&&g_test_v[2].records==7,"fold_users_apart");
    test_check(dir_fold(g_test_v,0)==0,"fold_empty");

    // 5. ls_width: 30-50 out of COLS (0 = not set)
    test_check(ls_width(0)==30&&ls_width(29)==30&&ls_width(30)==30&&ls_width(31)==31,"width_low");
    test_check(ls_width(50)==50&&ls_width(51)==50&&ls_width(80)==50&&ls_width(255)==50,"width_high");

    // 5b. ls_rows: not set = no pager; 0-3 = 4 (ROWS=0 is a value)
    test_check(ls_rows(SYSPROP_NONE)==0,"rows_none");
    test_check(ls_rows(0)==4&&ls_rows(3)==4&&ls_rows(4)==4,"rows_low");
    test_check(ls_rows(24)==24&&ls_rows(255)==255,"rows_value");

    // 6. dir_kb: rounded up
    test_check(dir_kb(0)==0&&dir_kb(1)==1&&dir_kb(8)==1&&dir_kb(9)==2&&dir_kb(260)==33,"kb_round");
    test_check(dir_kb(32768)==4096&&dir_kb(65535)==8192,"kb_large");

    // 7. dir_line: the size's K at width-12, the slots end at width, cut
    _test_line("ALPHA   TXT",0,6,30,"ALPHA   .TXT    1K","line_30_none");
    _test_line("ALPHA   TXT",DIR_ATTR_RO,6,30,"ALPHA   .TXT    1K R/O","line_30_ro");
    _test_line("BRAVO   COM",DIR_ATTR_SYS,18,30,"BRAVO   .COM    3K     SYS","line_30_sys");
    _test_line("ALL     DAT",DIR_ATTR_RO|DIR_ATTR_SYS|DIR_ATTR_ARC,32768,30,"ALL     .DAT 4096K R/O SYS ARC","line_30_all");
    _test_line("Z       ",0,0,30,"Z       .       0K","line_30_empty_type");
    _test_line("ALPHA   TXT",DIR_ATTR_RO,6,42,"ALPHA   .TXT                1K R/O","line_42_ro");
    _test_line("ALL     DAT",DIR_ATTR_RO|DIR_ATTR_SYS|DIR_ATTR_ARC,260,50,"ALL     .DAT                       33K R/O SYS ARC","line_50_all");
    _test_line("E       COM",DIR_ATTR_ARC,1,31,"E       .COM     1K         ARC","line_31_arc");

    // 8. ls_args: [D[U]:][pattern]
    _test_args("",LS_SAME,LS_SAME,"???????????","args_empty");
    _test_args(" B:",1,LS_SAME,"???????????","args_drive");
    _test_args(" B3:",1,3,"???????????","args_du");
    _test_args(" b3:*.com",1,3,"????????COM","args_lower");
    _test_args(" *.TXT",LS_SAME,LS_SAME,"????????TXT","args_pattern");
    _test_args(" A15:X",0,15,"X          ","args_a15");
    _test_args(" B03:AB?.T*",1,3,"AB?     T??","args_wild");
    _test_args(" B3",LS_SAME,LS_SAME,"B3         ","args_b3_is_name");
    _test_args("   D0:  ",3,0,"???????????","args_blanks");
    _test_args(" ABCDEFGH.TXT",LS_SAME,LS_SAME,"ABCDEFGHTXT","args_8_3");
    uint8_t d;
    uint8_t u;
    char pat[LS_PATTERN_LEN];
    test_check(!ls_args(" E:",&d,&u,pat),"args_e_refused");
    test_check(!ls_args(" B16:",&d,&u,pat),"args_b16_refused");
    test_check(!ls_args(" B123:",&d,&u,pat),"args_3_digits_refused");
    test_check(!ls_args(" BB:",&d,&u,pat),"args_bb_refused");
    test_check(!ls_args(" :X",&d,&u,pat),"args_colon_refused");
    test_check(!ls_args(" B:X:Y",&d,&u,pat),"args_two_colons_refused");
    test_check(!ls_args(" ABCDEFGHI.TXT",&d,&u,pat),"args_9_name_refused");
    test_check(!ls_args(" *.TXTX",&d,&u,pat),"args_4_type_refused");
    test_check(!ls_args(" A*B.TXT",&d,&u,pat),"args_after_star_refused");
    test_check(!ls_args(" X.Y.Z",&d,&u,pat),"args_two_dots_refused");
    test_check(!ls_args(" B: X",&d,&u,pat),"args_two_words_refused");

    // 9. dir_du: letter A-D, 0-2 digits 0-15, then ':' or the end
    d=0;
    u=0;
    test_check(dir_du("B3:",&d,&u)==3&&d==1&&u==3,"du_b3");
    test_check(dir_du("b:",&d,&u)==2&&d==1&&u==DIR_SAME,"du_lower");
    test_check(dir_du("D0",&d,&u)==2&&d==3&&u==0,"du_no_colon");
    test_check(dir_du("A15",&d,&u)==3&&d==0&&u==15,"du_a15");
    test_check(dir_du("C",&d,&u)==1&&d==2&&u==DIR_SAME,"du_letter");
    test_check(dir_du("A16:",&d,&u)==0,"du_16_refused");
    test_check(dir_du("E:",&d,&u)==0,"du_e_refused");
    test_check(dir_du("B123",&d,&u)==0,"du_3_digits_refused");
    test_check(dir_du("",&d,&u)==0,"du_empty_refused");
    test_check(dir_du("B3X",&d,&u)==0,"du_trailing_refused");

    // 10. dir_pattern and dir_match
    const char* ps="*.COM";
    char pn[DIR_NAME_LEN];
    test_check(dir_pattern(&ps,pn)&&memcmp(pn,"????????COM",DIR_NAME_LEN)==0&&*ps==0,"pattern_star");
    ps="a?c.t*";
    test_check(dir_pattern(&ps,pn)&&memcmp(pn,"A?C     T??",DIR_NAME_LEN)==0,"pattern_lower");
    ps="ABCDEFGHI";
    test_check(!dir_pattern(&ps,pn),"pattern_9_refused");
    test_check(dir_match("????????COM","PIP     COM")&&!dir_match("????????COM","PIP     TXT"),"match_type");
    test_check(dir_match("A?C     ???","ABC     TXT")&&dir_match("A?C     ???","AXC     COM")&&!dir_match("A?C     ???","ABD     TXT"),"match_char");
    // 11. dir_num, dir_du_text, dir_upper
    char nb[6];
    test_check(dir_num(nb,0)==1&&strcmp(nb,"0")==0&&dir_num(nb,65535)==5&&strcmp(nb,"65535")==0,"num_text");
    test_check(dir_du_text(nb,1,3)==3&&strcmp(nb,"B3:")==0&&dir_du_text(nb,0,0)==2&&strcmp(nb,"A:")==0,"du_text");
    test_check(dir_du_text(nb,3,15)==4&&strcmp(nb,"D15:")==0,"du_text_15");
    test_check(dir_upper('a')=='A'&&dir_upper('z')=='Z'&&dir_upper('A')=='A'&&dir_upper('{')=='{'&&dir_upper('`')=='`',"upper");
    test_check(dir_match("???????????","ANY     ONE")&&dir_match("PIP     COM","PIP     COM")&&!dir_match("PIP     COM","PIP     CO "),"match_all_exact");

    return test_result();
}

/************************************************************************/
/* Private                                                              */
/************************************************************************/

// Fills an entry.
static void _test_entry(struct dir_entry* e, uint8_t user, const char* name, uint8_t attr, uint16_t records) {
    memset(e,0,sizeof(*e));
    e->user=user;
    memcpy(e->name,name,DIR_NAME_LEN);
    e->attr=attr;
    e->records=records;
}

// Tells whether an entry holds the given user and name.
static int _test_is(const struct dir_entry* e, uint8_t user, const char* name) {
    return e->user==user&&memcmp(e->name,name,DIR_NAME_LEN)==0;
}

// The reference order for qsort.
static int _test_ref_cmp(const void* a, const void* b) {
    const struct dir_entry* x=(const struct dir_entry*)a;
    const struct dir_entry* y=(const struct dir_entry*)b;
    if (x->user!=y->user) {
        return (int)x->user-(int)y->user;
    }
    return memcmp(x->name,y->name,DIR_NAME_LEN);
}

// Lays out one entry and compares the line.
static void _test_line(const char* name, uint8_t attr, uint16_t records, uint8_t width, const char* want, const char* check) {
    struct dir_entry e;
    char line[LS_COLS_MAX+1];
    char padded[DIR_NAME_LEN+1];
    snprintf(padded,sizeof(padded),"%-*s",DIR_NAME_LEN,name);
    _test_entry(&e,0,padded,attr,records);
    memset(line,'#',sizeof(line));
    uint8_t len=dir_line(&e,width,line);
    int ok=strcmp(line,want)==0&&len==strlen(want)&&len<=width;
    if (!ok) {
        printf("  got '%s' (%u), want '%s'\n",line,(unsigned)len,want);
    }
    test_check(ok,check);
}

// Parses a tail and compares the result.
static void _test_args(const char* tail, uint8_t drive, uint8_t user, const char* pattern, const char* check) {
    uint8_t d=0;
    uint8_t u=0;
    char pat[LS_PATTERN_LEN];
    memset(pat,'#',sizeof(pat));
    int ok=ls_args(tail,&d,&u,pat)&&d==drive&&u==user&&memcmp(pat,pattern,LS_PATTERN_LEN)==0;
    if (!ok) {
        printf("  '%s': drive %u user %u pattern '%.*s'\n",tail,(unsigned)d,(unsigned)u,LS_PATTERN_LEN,pat);
    }
    test_check(ok,check);
}
