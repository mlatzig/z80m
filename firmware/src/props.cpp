// #######################################################################
// ###                                                                 ###
// ###                   Property Store (EEPROM)                       ###
// ###                                                                 ###
// #######################################################################
#include "props.h"
#include "disk.h"

#include <string.h>

/************************************************************************/
/* Definitions                                                          */
/************************************************************************/
// === Characters ===
#define PROPS_CHR_VAR           '%'			// starts a name in a command line
#define PROPS_CHR_SEP           ','			// between PATH entries
#define PROPS_CHR_SPACE         ' '			// may stand around a PATH entry
#define PROPS_CASE_BIT          0x20		// a-z minus this is A-Z

// === PATH ===
#define PROPS_KEY_PATH          "PATH"		// the reserved key of the program search
#define PROPS_USERS             16			// user areas 0-15
#define PROPS_USER_DIGITS       2			// digits of a user number
#define PROPS_DU_SHIFT          4			// drive in the high nibble, user in the low one
#define PROPS_DU_USER           0x0F		// user bits

/************************************************************************/
/* SRAM                                                                 */
/************************************************************************/
static props_read_t g_props_rd;				// EEPROM: read
static props_write_t g_props_wr;			// EEPROM: write
static uint8_t g_props_out[PROPS_LINE_MAX+1];	// the expanded line, copied back when it fits

/************************************************************************/
/* Prototypes                                                           */
/************************************************************************/

/**
 * Tells whether a character may stand in a key.
 *
 * @param c (I) Character.
 * @return 1 for A-Z 0-9 _.
 */
static uint8_t _props_keychar(uint8_t c);

/**
 * Tells whether a slot holds a well-formed key.
 *
 * @param slot (I) At least PROPS_KEY_LEN bytes.
 * @return 1 for key characters followed by NUL padding.
 */
static uint8_t _props_used(const uint8_t* slot);

/**
 * Gives the EEPROM address of a slot.
 *
 * @param i (I) Index 0..PROPS_COUNT-1.
 * @return Address.
 */
static uint16_t _props_addr(uint8_t i);

/**
 * Looks a key up.
 *
 * @param key (I) PROPS_KEY_LEN bytes, NUL padded.
 * @param slot (O) PROPS_SLOT bytes when found.
 * @return The index, or PROPS_NONE.
 */
static uint8_t _props_find(const uint8_t* key, uint8_t* slot);

/**
 * Gives the first free slot.
 *
 * @return The index, or PROPS_NONE when the store is full.
 */
static uint8_t _props_free();

/**
 * Parses one PATH entry.
 *
 * @param s (I) The entry's characters.
 * @param len (I) Their number.
 * @param du (O) Drive in the high nibble, user in the low one.
 * @return 1 when well-formed.
 */
static uint8_t _props_entry(const uint8_t* s, uint8_t len, uint8_t* du);

/************************************************************************/
/* Public                                                               */
/************************************************************************/

// Sets the EEPROM hooks.
void props_init(props_read_t rd, props_write_t wr) {
    g_props_rd=rd;
    g_props_wr=wr;
}

// Counts the occupied slots.
uint8_t props_count() {
    uint8_t slot[PROPS_SLOT];
    uint8_t n=0;
    for (uint8_t i=props_walk(PROPS_NONE,slot);i!=PROPS_NONE;i=props_walk(i,slot)) {
        n++;
    }
    return n;
}

// Gives the next occupied slot.
uint8_t props_walk(uint8_t from, uint8_t* slot) {
    for (uint8_t i=(uint8_t)(from+1);i<PROPS_COUNT;i++) {	// PROPS_NONE+1 wraps to 0
        g_props_rd(_props_addr(i),slot,PROPS_SLOT);
        if (_props_used(slot)) {
            return i;
        }
    }
    return PROPS_NONE;
}

// Looks a key up.
uint8_t props_find(const char* key, uint8_t* slot) {
    uint8_t k[PROPS_KEY_LEN];
    memset(k,0,sizeof(k));
    uint8_t len=(uint8_t)strlen(key);
    if (len>PROPS_KEY_LEN) {
        return PROPS_NONE;
    }
    memcpy(k,key,len);
    return _props_find(k,slot);
}

// Sets or deletes a property from a "NAME=VALUE" / "NAME=" line.
uint8_t props_assign(const char* line) {
    const char* eq=strchr(line,PROPS_CHR_EQ);
    if (eq==NULL) {
        return PROPS_ERR_NO_EQ;
    }
    uint8_t klen=(uint8_t)(eq-line);
    if (klen==0||klen>PROPS_KEY_LEN) {
        return PROPS_ERR_KEY;
    }
    uint8_t slot[PROPS_SLOT];
    memset(slot,0,sizeof(slot));
    for (uint8_t i=0;i<klen;i++) {
        if (!_props_keychar((uint8_t)line[i])) {
            return PROPS_ERR_KEY;
        }
        slot[i]=(uint8_t)line[i];
    }
    const char* value=eq+1;
    uint8_t vlen=0;
    while (value[vlen]!=0) {
        if (vlen>=PROPS_VALUE_LEN) {
            return PROPS_ERR_LONG;
        }
        uint8_t c=(uint8_t)value[vlen];
        if (c<PROPS_CHR_FIRST||c>PROPS_CHR_LAST) {
            return PROPS_ERR_VALUE;
        }
        slot[PROPS_KEY_LEN+vlen]=c;
        vlen++;
    }
    uint8_t old[PROPS_SLOT];
    uint8_t at=_props_find(slot,old);
    if (vlen==0) {
        if (at==PROPS_NONE) {
            return PROPS_ERR_NOT_FOUND;
        }
        memset(slot,0,sizeof(slot));		// a deleted slot is all zeros
    } else if (at==PROPS_NONE) {
        at=_props_free();
        if (at==PROPS_NONE) {
            return PROPS_ERR_FULL;
        }
    }
    g_props_wr(_props_addr(at),slot,PROPS_SLOT);
    return PROPS_OK;
}

// Expands every %NAME of a command line, in place.
uint8_t props_expand(uint8_t* line) {
    uint8_t slot[PROPS_SLOT];
    uint8_t w=0;
    uint8_t r=0;
    while (r<PROPS_LINE_MAX&&line[r]!=0) {
        uint8_t c=line[r++];
        const uint8_t* src=&c;				// what goes out: the character, or a value
        uint8_t n=1;
        if (c==PROPS_CHR_VAR) {
            if (line[r]==PROPS_CHR_VAR) {
                r++;						// %% is one %
            } else {
                uint8_t key[PROPS_KEY_LEN];
                memset(key,0,sizeof(key));
                uint8_t k=0;
                while ((uint8_t)(r+k)<PROPS_LINE_MAX&&_props_keychar(line[r+k])&&k<=PROPS_KEY_LEN) {
                    if (k<PROPS_KEY_LEN) {
                        key[k]=line[r+k];
                    }
                    k++;
                }
                // a name of nine or more stays as typed, not matched on eight
                if (k>0&&k<=PROPS_KEY_LEN&&_props_find(key,slot)!=PROPS_NONE) {
                    r=(uint8_t)(r+k);
                    src=&slot[PROPS_KEY_LEN];
                    n=(uint8_t)strnlen((const char*)src,PROPS_VALUE_LEN);
                }
            }
        }
        if ((uint16_t)(w+n)>PROPS_LINE_MAX) {
            return 0;
        }
        memcpy(&g_props_out[w],src,n);
        w=(uint8_t)(w+n);
    }
    if (r==PROPS_LINE_MAX&&line[r]!=0) {
        return 0;							// no NUL in 128 bytes: never cut a line short
    }
    memcpy(line,g_props_out,w);
    line[w]=0;
    return 1;
}

// Gives one entry of PATH.
uint8_t props_path(uint8_t n, uint8_t* drive, uint8_t* user) {
    uint8_t slot[PROPS_SLOT+1];
    if (props_find(PROPS_KEY_PATH,slot)==PROPS_NONE) {
        return 0;
    }
    slot[PROPS_SLOT]=0;						// a full value ends here
    const uint8_t* s=&slot[PROPS_KEY_LEN];
    for (;;) {
        uint8_t len=0;
        while (s[len]!=0&&s[len]!=PROPS_CHR_SEP) {
            len++;
        }
        uint8_t du;
        if (_props_entry(s,len,&du)) {
            if (n==0) {
                *drive=(uint8_t)(du>>PROPS_DU_SHIFT);
                *user=(uint8_t)(du&PROPS_DU_USER);
                return 1;
            }
            n--;
        }
        if (s[len]==0) {
            return 0;
        }
        s+=len+1;							// behind the ','
    }
}

/************************************************************************/
/* Private                                                              */
/************************************************************************/

// Tells whether a character may stand in a key.
static uint8_t _props_keychar(uint8_t c) {
    return (c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='_';
}

// Tells whether a slot holds a well-formed key.
static uint8_t _props_used(const uint8_t* slot) {
    if (!_props_keychar(slot[0])) {
        return 0;
    }
    uint8_t end=0;
    for (uint8_t i=1;i<PROPS_KEY_LEN;i++) {
        if (slot[i]==0) {
            end=1;
        } else if (end||!_props_keychar(slot[i])) {
            return 0;						// a character after the padding, or a bad one
        }
    }
    return 1;
}

// Gives the EEPROM address of a slot.
static uint16_t _props_addr(uint8_t i) {
    return (uint16_t)(PROPS_EEPROM_ADDR+(uint16_t)i*PROPS_SLOT);
}

// Looks a key up.
static uint8_t _props_find(const uint8_t* key, uint8_t* slot) {
    for (uint8_t i=props_walk(PROPS_NONE,slot);i!=PROPS_NONE;i=props_walk(i,slot)) {
        if (memcmp(slot,key,PROPS_KEY_LEN)==0) {
            return i;
        }
    }
    return PROPS_NONE;
}

// Gives the first free slot.
static uint8_t _props_free() {
    uint8_t key[PROPS_KEY_LEN];
    for (uint8_t i=0;i<PROPS_COUNT;i++) {
        g_props_rd(_props_addr(i),key,PROPS_KEY_LEN);
        if (!_props_used(key)) {
            return i;
        }
    }
    return PROPS_NONE;
}

// Parses one PATH entry.
static uint8_t _props_entry(const uint8_t* s, uint8_t len, uint8_t* du) {
    while (len>0&&s[len-1]==PROPS_CHR_SPACE) {
        len--;								// spaces behind the entry
    }
    while (len>0&&s[0]==PROPS_CHR_SPACE) {
        s++;								// and in front of it
        len--;
    }
    if (len==0||len>1+PROPS_USER_DIGITS) {
        return 0;
    }
    uint8_t drive=(uint8_t)((s[0]&~PROPS_CASE_BIT)-'A');	// a-d as A-D
    if (drive>=DISK_COUNT) {
        return 0;							// no such disk (E-P), or no letter at all
    }
    uint8_t user=0;
    for (uint8_t i=1;i<len;i++) {
        if (s[i]<'0'||s[i]>'9') {
            return 0;
        }
        user=(uint8_t)(user*10+(s[i]-'0'));
    }
    if (user>=PROPS_USERS) {
        return 0;
    }
    *du=(uint8_t)((drive<<PROPS_DU_SHIFT)|user);
    return 1;
}
