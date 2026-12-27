// #######################################################################
// ###                                                                 ###
// ###             Host Unit Tests - Property Store (EEPROM)           ###
// ###                                                                 ###
// #######################################################################
// Built with the PC compiler (w64devkit g++), links firmware/src/props.cpp
// against a fake 1 KB EEPROM. Exit code = number of failed checks.
#include "props.h"
#include "testlib.h"

#include <stdio.h>
#include <string.h>

/************************************************************************/
/* Definitions                                                          */
/************************************************************************/
#define TEST_EEPROM_SIZE        1024		// bytes of the ATmega328P's EEPROM
#define TEST_ERASED             0xFF		// a fresh EEPROM cell
#define TEST_LINE_BUF           (PROPS_LINE_MAX+1)	// the scratchpad

/************************************************************************/
/* SRAM                                                                 */
/************************************************************************/
static uint8_t g_test_ee[TEST_EEPROM_SIZE];	// the fake EEPROM
static uint8_t g_test_bad_access;			// set by an access outside the store
static uint8_t g_test_line[TEST_LINE_BUF];	// a command line, as in the scratchpad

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
 * Hook: reads from the fake EEPROM.
 *
 * @param addr (I) EEPROM address.
 * @param buf (O) len bytes.
 * @param len (I) Bytes.
 */
static void _test_read(uint16_t addr, uint8_t* buf, uint8_t len);

/**
 * Hook: writes into the fake EEPROM.
 *
 * @param addr (I) EEPROM address.
 * @param buf (I) len bytes.
 * @param len (I) Bytes.
 */
static void _test_write(uint16_t addr, const uint8_t* buf, uint8_t len);

/**
 * Expands a line in g_test_line.
 *
 * @param in (I) The line, NUL terminated.
 * @param want (I) Expected result, NULL for too long (line unchanged).
 * @param name (I) Name of the check.
 */
static void _test_expand(const char* in, const char* want, const char* name);

/**
 * Tells whether PATH entry n is the given drive and user.
 *
 * @param n (I) Index.
 * @param drive (I) Expected drive 0-15.
 * @param user (I) Expected user 0-15.
 * @return 1 if so.
 */
static int _test_path(uint8_t n, uint8_t drive, uint8_t user);

/**
 * Tells whether a key is stored with the given value.
 *
 * @param key (I) Key.
 * @param value (I) Expected value.
 * @return 1 if so.
 */
static int _test_value(const char* key, const char* value);

/************************************************************************/
/* Public                                                               */
/************************************************************************/

// Runs all checks.
int main() {
    uint8_t slot[PROPS_SLOT];
    memset(g_test_ee,TEST_ERASED,sizeof(g_test_ee));
    props_init(_test_read,_test_write);

    // 1. a fresh EEPROM is an empty store
    test_check(props_count()==0,"fresh_empty");
    test_check(props_walk(PROPS_NONE,slot)==PROPS_NONE,"fresh_walk");
    test_check(props_find("PATH",slot)==PROPS_NONE,"fresh_find");

    // 2. set, find, overwrite, delete
    test_check(props_assign("ED=WS")==PROPS_OK,"set");
    test_check(props_count()==1,"set_count");
    test_check(_test_value("ED","WS"),"set_value");
    test_check(props_assign("ED=VDE266")==PROPS_OK&&props_count()==1&&_test_value("ED","VDE266"),"overwrite");
    test_check(props_assign("Mixed=Case Kept")==PROPS_ERR_KEY,"key_lower_refused");
    test_check(props_assign("M=Case Kept 1")==PROPS_OK&&_test_value("M","Case Kept 1"),"value_case_kept");
    test_check(props_assign("ED=")==PROPS_OK&&props_count()==1&&props_find("ED",slot)==PROPS_NONE,"delete");
    test_check(props_assign("ED=")==PROPS_ERR_NOT_FOUND,"delete_missing");
    test_check(props_assign("M=")==PROPS_OK&&props_count()==0,"delete_last");

    // 3. refusals, store unchanged
    test_check(props_assign("=X")==PROPS_ERR_KEY,"empty_key");
    test_check(props_assign("NINECHARS=X")==PROPS_ERR_KEY,"nine_chars");
    test_check(props_assign("A-B=X")==PROPS_ERR_KEY,"bad_char");
    test_check(props_assign("NOEQUAL")==PROPS_ERR_NO_EQ,"no_equal");
    test_check(props_assign("")==PROPS_ERR_NO_EQ,"empty_line");
    test_check(props_assign("V=1234567890123456789012345")==PROPS_ERR_LONG,"value_25");
    test_check(props_assign("V=12345678901234567890123\t")==PROPS_ERR_VALUE,"value_control");
    test_check(props_assign("EIGHT_8C=123456789012345678901234")==PROPS_OK&&_test_value("EIGHT_8C","123456789012345678901234"),"key_8_value_24");
    test_check(props_count()==1,"refusals_unchanged");

    // 4. 31 keys fill the store, the 32nd is refused, an existing key still changes
    char line[16];
    for (uint8_t i=1;i<PROPS_COUNT;i++) {
        snprintf(line,sizeof(line),"K%u=%u",i,i);
        props_assign(line);
    }
    test_check(props_count()==PROPS_COUNT,"full_31");
    test_check(props_assign("K99=X")==PROPS_ERR_FULL,"full_32nd");
    test_check(props_assign("K5=FIVE")==PROPS_OK&&_test_value("K5","FIVE"),"full_overwrite");
    uint8_t walked=0;
    for (uint8_t i=props_walk(PROPS_NONE,slot);i!=PROPS_NONE;i=props_walk(i,slot)) {
        walked++;
    }
    test_check(walked==PROPS_COUNT,"walk_31");

    // 5. a deleted slot ($00) is reused, so is a $FF slot; the config block stays
    test_check(props_assign("K7=")==PROPS_OK&&g_test_ee[PROPS_EEPROM_ADDR+7*PROPS_SLOT]==0,"deleted_zero");
    test_check(props_assign("NEW=1")==PROPS_OK&&props_count()==PROPS_COUNT,"deleted_reused");
    for (uint8_t i=0;i<PROPS_COUNT;i++) {
        g_test_ee[PROPS_EEPROM_ADDR+i*PROPS_SLOT]=(i&1)?0x00:TEST_ERASED;
    }
    test_check(props_count()==0,"all_free");
    // bytes left by other firmware: not a clean key, so free and overwritten
    memcpy(&g_test_ee[PROPS_EEPROM_ADDR],"A\xFF\xFF\xFF\xFF\xFF\xFF\xFF",PROPS_KEY_LEN);
    memcpy(&g_test_ee[PROPS_EEPROM_ADDR+PROPS_SLOT],"AB\0C\0\0\0\0",PROPS_KEY_LEN);
    memcpy(&g_test_ee[PROPS_EEPROM_ADDR+2*PROPS_SLOT],"ab\0\0\0\0\0\0",PROPS_KEY_LEN);
    test_check(props_count()==0,"junk_free");
    test_check(props_assign("J=1")==PROPS_OK&&g_test_ee[PROPS_EEPROM_ADDR]=='J'&&g_test_ee[PROPS_EEPROM_ADDR+1]==0,"junk_overwritten");
    test_check(props_assign("J=")==PROPS_OK&&props_count()==0,"junk_clean");
    int config=1;
    for (uint16_t i=0;i<PROPS_EEPROM_ADDR;i++) {
        if (g_test_ee[i]!=TEST_ERASED) {
            config=0;
        }
    }
    test_check(config&&!g_test_bad_access,"config_untouched");

    // 6. EXPAND
    props_assign("F=D:T.TXT");
    props_assign("L=123456789012345678901234");
    props_assign("P=%F");
    props_assign("LOW=mixed");
    _test_expand("TYPE %F","TYPE D:T.TXT","exp_value");
    _test_expand("TYPE %F,X","TYPE D:T.TXT,X","exp_ends_at_nonkey");
    _test_expand("TYPE %FF","TYPE %FF","exp_unknown");
    _test_expand("ERA %TMEP*.*","ERA %TMEP*.*","exp_unknown_wild");
    _test_expand("A %","A %","exp_percent_end");
    _test_expand("A % B","A % B","exp_percent_space");
    _test_expand("%ABCDEFGHI","%ABCDEFGHI","exp_nine_chars");
    _test_expand("A %% B","A % B","exp_double");
    _test_expand("%%F","%F","exp_double_key");
    _test_expand("%P","%F","exp_no_second_pass");
    _test_expand("X %LOW","X mixed","exp_case");
    _test_expand("NOTHING","NOTHING","exp_none");
    char buf[TEST_LINE_BUF];
    char want[TEST_LINE_BUF];
    // 5 x 24 + 7 = 127 characters: fits exactly
    snprintf(buf,sizeof(buf),"1234567%%L%%L%%L%%L%%L");
    snprintf(want,sizeof(want),"1234567%s%s%s%s%s","123456789012345678901234","123456789012345678901234",
        "123456789012345678901234","123456789012345678901234","123456789012345678901234");
    _test_expand(buf,want,"exp_127");
    snprintf(buf,sizeof(buf),"12345678%%L%%L%%L%%L%%L");
    _test_expand(buf,NULL,"exp_128_too_long");
    _test_expand("%L%L%L%L%L%L",NULL,"exp_144_too_long");
    memset(g_test_line,'A',sizeof(g_test_line));			// no NUL in 128 bytes
    test_check(props_expand(g_test_line)==0&&g_test_line[PROPS_LINE_MAX]=='A',"exp_no_nul_refused");

    // 7. PATH
    uint8_t d;
    uint8_t u;
    test_check(props_path(0,&d,&u)==0,"path_none");
    props_assign("PATH=A0,B3,C");
    test_check(_test_path(0,0,0)&&_test_path(1,1,3)&&_test_path(2,2,0),"path_three");
    test_check(props_path(3,&d,&u)==0,"path_past_end");
    props_assign("PATH= a15 , d ,b12");
    test_check(_test_path(0,0,15)&&_test_path(1,3,0)&&_test_path(2,1,12)&&props_path(3,&d,&u)==0,"path_case_spaces");
    props_assign("PATH=A0,Q1,B16,,C2,D1X,D,B 3");
    test_check(_test_path(0,0,0)&&_test_path(1,2,2)&&_test_path(2,3,0)&&props_path(3,&d,&u)==0,"path_junk_skipped");
    props_assign("PATH=E0,P15,A1");
    test_check(_test_path(0,0,1)&&props_path(1,&d,&u)==0,"path_no_disk_skipped");
    props_assign("PATH=A123,@,[");
    test_check(props_path(0,&d,&u)==0,"path_three_digits_and_signs");
    props_assign("PATH=Z");
    test_check(props_path(0,&d,&u)==0,"path_only_junk");

    test_check(!g_test_bad_access,"no_bad_access");
    return test_result();
}

/************************************************************************/
/* Private                                                              */
/************************************************************************/

// Hook: reads from the fake EEPROM.
static void _test_read(uint16_t addr, uint8_t* buf, uint8_t len) {
    if (addr<PROPS_EEPROM_ADDR||addr+len>TEST_EEPROM_SIZE) {
        g_test_bad_access=1;
        return;
    }
    memcpy(buf,&g_test_ee[addr],len);
}

// Hook: writes into the fake EEPROM.
static void _test_write(uint16_t addr, const uint8_t* buf, uint8_t len) {
    if (addr<PROPS_EEPROM_ADDR||addr+len>TEST_EEPROM_SIZE) {
        g_test_bad_access=1;
        return;
    }
    memcpy(&g_test_ee[addr],buf,len);
}

// Expands a line in g_test_line.
static void _test_expand(const char* in, const char* want, const char* name) {
    memset(g_test_line,0x55,sizeof(g_test_line));
    strcpy((char*)g_test_line,in);
    uint8_t ok=props_expand(g_test_line);
    if (want==NULL) {
        test_check(!ok&&strcmp((const char*)g_test_line,in)==0,name);
    } else {
        int same=ok&&strcmp((const char*)g_test_line,want)==0;
        if (!same) {
            printf("  '%s' -> '%s'\n",in,(const char*)g_test_line);
        }
        test_check(same,name);
    }
}

// Tells whether PATH entry n is the given drive and user.
static int _test_path(uint8_t n, uint8_t drive, uint8_t user) {
    uint8_t d=0xEE;
    uint8_t u=0xEE;
    return props_path(n,&d,&u)&&d==drive&&u==user;
}

// Tells whether a key is stored with the given value.
static int _test_value(const char* key, const char* value) {
    uint8_t slot[PROPS_SLOT];
    if (props_find(key,slot)==PROPS_NONE) {
        return 0;
    }
    char v[PROPS_VALUE_LEN+1];
    memcpy(v,&slot[PROPS_KEY_LEN],PROPS_VALUE_LEN);
    v[PROPS_VALUE_LEN]=0;
    return strcmp(v,value)==0;
}
