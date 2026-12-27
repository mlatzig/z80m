// #######################################################################
// ###                                                                 ###
// ###            Host Unit Tests - FM (no CP/M calls)                 ###
// ###                                                                 ###
// #######################################################################
// Built with the PC compiler (w64devkit g++), links z80/fm/panel.c,
// z80/fm/key.c, z80/lib/match.c and z80/lib/dirname.c. Exit code = number of failed checks.
#include "fm.h"
#include "testlib.h"

#include <stdio.h>
#include <string.h>

/************************************************************************/
/* Definitions                                                          */
/************************************************************************/
#define TEST_FILES              40			// entries of the test panel
#define TEST_QUEUE              16			// bytes of a key sequence
#define TEST_LIST               22			// rows of files at 80 x 24

/************************************************************************/
/* SRAM                                                                 */
/************************************************************************/
static struct dir_entry g_test_v[TEST_FILES];	// the panel's list
static uint8_t g_test_q[TEST_QUEUE];		// key bytes
static uint8_t g_test_qn;					// bytes in g_test_q
static uint8_t g_test_qi;					// next byte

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
 * The next key byte, 0 at the end (wait and poll on the host).
 *
 * @return Byte.
 */
static uint8_t _test_get();

/**
 * Decodes a key sequence.
 *
 * @param bytes (I) The bytes.
 * @param n (I) Bytes.
 * @return FM_K_* of the first key.
 */
static uint8_t _test_key(const char* bytes, uint8_t n);

/**
 * A panel over g_test_v with n files F00..F39, .COM for odd, .TXT for even.
 *
 * @param p (O) Panel.
 * @param n (I) Files.
 */
static void _test_panel(struct fm_panel* p, uint16_t n);

/************************************************************************/
/* Public                                                               */
/************************************************************************/

// Runs all checks.
int main() {
    struct fm_geom g;
    struct fm_panel p;

    // 1. geometry: clamps, panel, entry (mark column + line of 30-50)
    fm_geom(0,0,&g);
    test_check(g.width==80&&g.height==24&&g.panel==39&&g.entry==38&&g.list==TEST_LIST,"geom_unset");
    fm_geom(63,7,&g);
    test_check(g.width==64&&g.height==8&&g.panel==31&&g.entry==30&&g.list==6,"geom_min");
    fm_geom(132,61,&g);
    test_check(g.width==132&&g.height==60&&g.panel==65&&g.entry==50,"geom_max");
    fm_geom(200,24,&g);
    test_check(g.width==132,"geom_over");
    fm_geom(100,30,&g);
    test_check(g.panel==49&&g.entry==48&&g.list==28,"geom_100");

    // 2. moving: down past the page scrolls, up at the top stays, pages
    _test_panel(&p,TEST_FILES);
    fm_move(&p,-1,TEST_LIST);
    test_check(p.cur==0&&p.top==0,"move_top_stays");
    fm_move(&p,21,TEST_LIST);
    test_check(p.cur==21&&p.top==0,"move_last_row");
    fm_move(&p,1,TEST_LIST);
    test_check(p.cur==22&&p.top==1,"move_scrolls");
    fm_move(&p,TEST_LIST,TEST_LIST);
    test_check(p.cur==39&&p.top==18,"move_page_down_clamps");
    fm_move(&p,-TEST_LIST,TEST_LIST);
    test_check(p.cur==17&&p.top==17,"move_page_up");
    fm_move(&p,-TEST_LIST,TEST_LIST);
    test_check(p.cur==0&&p.top==0,"move_page_up_top");
    _test_panel(&p,3);
    fm_move(&p,TEST_LIST,TEST_LIST);
    test_check(p.cur==2&&p.top==0,"move_short_list");
    _test_panel(&p,0);
    fm_move(&p,1,TEST_LIST);
    test_check(p.cur==0&&p.top==0,"move_empty");

    // 3. marks, pattern, find, reselect
    _test_panel(&p,TEST_FILES);
    fm_toggle(&p);
    test_check(fm_marks(&p)==1&&(p.v[0].pad&FM_MARK),"mark_toggle");
    fm_toggle(&p);
    test_check(fm_marks(&p)==0,"mark_untoggle");
    fm_mark_all(&p,"????????COM");
    test_check(fm_marks(&p)==20&&(p.v[1].pad&FM_MARK)&&!(p.v[0].pad&FM_MARK),"mark_pattern");
    fm_mark_all(&p,0);
    test_check(fm_marks(&p)==0,"mark_clear");
    test_check(fm_find(&p,"F07     COM")==7&&fm_find(&p,"NOPE    COM")==TEST_FILES,"find");
    fm_reselect(&p,"F30     TXT",5,TEST_LIST);
    test_check(p.cur==30&&p.top==9,"reselect_name");
    fm_reselect(&p,"GONE    TXT",5,TEST_LIST);
    test_check(p.cur==5,"reselect_row");
    _test_panel(&p,3);
    fm_reselect(&p,"GONE    TXT",10,TEST_LIST);
    test_check(p.cur==2,"reselect_row_clamped");
    // a list that shrank under a scrolled view: top pulled back
    _test_panel(&p,TEST_FILES);
    fm_move(&p,TEST_FILES,TEST_LIST);
    p.n=30;
    fm_reselect(&p,"GONE    TXT",39,TEST_LIST);
    test_check(p.cur==29&&p.top==8,"reselect_shrunk_top");
    p.n=12;
    fm_reselect(&p,"GONE    TXT",29,TEST_LIST);
    test_check(p.cur==11&&p.top==0,"reselect_shrunk_short");

    // 4. keys
    test_check(_test_key("\x1b[A",3)==FM_K_UP&&_test_key("\x1b[B",3)==FM_K_DOWN,"key_arrows");
    test_check(_test_key("\x1bOA",3)==FM_K_UP&&_test_key("\x1bOB",3)==FM_K_DOWN,"key_arrows_app");
    test_check(_test_key("\x1b[5~",4)==FM_K_PGUP&&_test_key("\x1b[6~",4)==FM_K_PGDN,"key_pages");
    test_check(_test_key("\x1b",1)==FM_K_ESC,"key_esc_alone");
    test_check(_test_key("\x1b[1;5A",6)==FM_K_NONE&&g_test_qi==6,"key_unknown_read_to_end");
    test_check(_test_key("\x1b[C",3)==FM_K_NONE,"key_right_ignored");
    test_check(_test_key("\x05",1)==FM_K_UP&&_test_key("\x18",1)==FM_K_DOWN,"key_diamond");
    test_check(_test_key("\x12",1)==FM_K_PGUP&&_test_key("\x03",1)==FM_K_PGDN,"key_diamond_pages");
    test_check(_test_key("\t",1)==FM_K_TAB&&_test_key(" ",1)==FM_K_MARK,"key_tab_space");
    test_check(_test_key("\x0b" "c",2)==FM_K_COPY&&_test_key("\x0b" "C",2)==FM_K_COPY&&_test_key("\x0b\x03",2)==FM_K_COPY,"key_ctrl_k_case_free");
    test_check(_test_key("\x0b" "d",2)==FM_K_DEL&&_test_key("\x0b" "r",2)==FM_K_REN&&_test_key("\x0b" "a",2)==FM_K_ATTR,"key_ctrl_k_ops");
    test_check(_test_key("\x0b" "f",2)==FM_K_FIND&&_test_key("\x0b" "u",2)==FM_K_DU&&_test_key("\x0b" "e",2)==FM_K_READ&&_test_key("\x0b" "q",2)==FM_K_QUIT,"key_ctrl_k_rest");
    test_check(_test_key("\x0b" "z",2)==FM_K_NONE&&_test_key("\x0b\x1b",2)==FM_K_NONE,"key_ctrl_k_unknown_esc");
    test_check(_test_key("x",1)==FM_K_NONE,"key_other");

    return test_result();
}

/************************************************************************/
/* Private                                                              */
/************************************************************************/

// The next key byte, 0 at the end.
static uint8_t _test_get() {
    return (g_test_qi<g_test_qn)?g_test_q[g_test_qi++]:0;
}

// Decodes a key sequence.
static uint8_t _test_key(const char* bytes, uint8_t n) {
    memcpy(g_test_q,bytes,n);
    g_test_qn=n;
    g_test_qi=0;
    return fm_key(_test_get,_test_get);
}

// A panel over g_test_v with n files.
static void _test_panel(struct fm_panel* p, uint16_t n) {
    memset(p,0,sizeof(*p));
    memset(g_test_v,0,sizeof(g_test_v));
    for (uint16_t i=0;i<n;i++) {
        char name[DIR_NAME_LEN+1];
        snprintf(name,sizeof(name),"F%02u     %s",(unsigned)(i%100),(i&1)?"COM":"TXT");
        memcpy(g_test_v[i].name,name,DIR_NAME_LEN);
        g_test_v[i].records=(uint16_t)i;
    }
    p->v=g_test_v;
    p->n=n;
    p->max=TEST_FILES;
}
