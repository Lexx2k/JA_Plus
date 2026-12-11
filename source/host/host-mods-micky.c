#include "host-text.h"
/* Micky, the travelling dealer of Deadly Games, on the map screen (patch-micky.ps1).
 *
 * How he works (the Deadly Games routines are named in brackets, DG.EXE 1.13 listing):
 *
 *   - Once per day, when the map screen opens after the office, one roll decides whether he
 *     comes [loc_BB474]: never before "firstDay", then "chancePercent" in 100. When he comes,
 *     one lot is made: 2 to 5 item types picked from the three groups of the stock table
 *     (every group equally often, every priced row of a group equally often), ammunition or
 *     a detonator thrown in with 75 %, three condition classes (true, priced, claimed), four
 *     amounts (true value, his valuation, asking price, reserve) and a firmness.
 *   - After "delaySeconds" his panel opens over the map [loc_BD37C]: four spoken lines
 *     (greeting, size of the lot, claimed condition, asking price), the lot (picture, name,
 *     count), an amount field with arrows, OFFER and CANCEL [loc_BC994].
 *   - The bid is held back from the cash [loc_BD20C]. A hidden second customer may outbid or
 *     tie [loc_BC044]; then Micky comes back after 5-10 s with a new minimum and the player
 *     bids again or drops out [loc_BCAD8]. Otherwise he answers after 10-20 s: sold when the
 *     bid reaches his reserve, refused when not [loc_BC440]. Bought items go into the base
 *     stock at once, with their true condition.
 *   - The day cannot start while a bid is undecided.
 *   - Selling to him [loc_BFCA8], patch-micky2.ps1: on the team screen's equipment view the item
 *     on the pointer (taken from the QTY / AVAILABLE list of the base stock, or from a merc) is
 *     offered with the "$" button or the S key. Only on a day he came, when a second roll
 *     ("buysChancePercent") says he buys, and not before the first visit is over. He values the
 *     item (price, condition, today's demand for it, less the more he already holds), opens at
 *     half of that and goes up to 90-110 % of it; the player accepts, or asks for more and he
 *     takes it, shrugs, raises, names his last price or loses patience and leaves it. What he
 *     buys goes into his own stock, which makes the same item cheaper in his later lots and
 *     which other customers thin out every day.
 *   New optional keys of micky.json: buysChancePercent (85), sellOfferPercent (50),
 *   sellLimitPercent [90, 110], sellNoDemandPercent (20).
 *
 * Everything is drawn into the game's own 320x200 frame with the game's own routines (text,
 * item pictures, the talking face, message box), reached through micky_guest and the list
 * guest_micky_ptrs below. His pictures are the PNG files of data\micky\ (indexed:
 * a pixel value is the game's colour number; the panel uses the map screen's palette), his
 * lines are data\voices\micky\stringtable.xml, his voice data\voices\micky\speech\<line>[A|B].wav and
 * data\voices\micky\amounts\<number>.wav. A line is put together (first half, the amount in pieces,
 * second half), written as a one-entry speech archive MIC\SAY into the write folder and played
 * by the game's own speech path, so the face moves while he talks.
 *
 * Data: data\micky.json (enabled, chancePercent, firstDay, delaySeconds, ammoAddOnPercent,
 * stock rows { item, group, quantity one|stack|ammo, chance 0-100 (default 100: every row of a
 * group equally often, as in Deadly Games; 0: never offered) }, optional priceCeilings), prices and
 * tiers from data\items.json ("price", "shopTier"; no price = never sold).
 * Setting: "micky": 1/0 in settings.json (HostSettingsDir), overridden by ja-settings.json in
 * the write folder. Default 1.
 *
 * Saves: the game appends a block after its last save block (quick.sav and the slot saves):
 * how often Micky was met, the outcome of the last ten visits (they choose his greeting) and
 * the base stock of added items (136 and up), which the game's own stock block leaves out; behind
 * that his patience, his own stock and the demand per item (a block without them is an older one).
 *
 * Test switches (environment, tests only): JA_MICKY_FORCE=1 he comes whatever the roll and the
 * day; JA_MICKY_SEED=<n> own random numbers from this seed; JA_MICKY_RIVAL=<n> the second
 * customer bids as high as he can in the first n decisions and not at all afterwards (0 never);
 * JA_MICKY_WAIT=<ms> fixed waiting time; JA_MICKY_BID=<n> the first n bid boxes are answered at once
 * with the amount they show.
 *
 * Nothing has to be initialised: the data is read when the map screen first opens.
 * build-host.cmd has to compile and link this file.
 */
#define _CRT_SECURE_NO_WARNINGS
#include <stdint.h>
#include "host-keybindings.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include "host-hook.h"
#include "host-campaign-save.h"
#include "host-png.h"
#include "host-platform.h"
#include "host-sys.h"
#include "host-sneak.h"

const char *HostModsDataDir(void);   /* host-mods-data.c */
const char *HostSettingsDir(void);   /* host-mods-window.c */
extern unsigned char guest_items[256 * 12];
extern unsigned char guest_weapons[256 * 6];
extern unsigned char guest_stock[];
extern char guest_item_names[256 * 15];

/* ---- the game ------------------------------------------------------------------------------ */

/* What the host needs of the game, by index (enum below; once the list guest_micky_ptrs of
 * patch-micky.ps1). */
GUEST_LABEL(loc_95678);
GUEST_LABEL(loc_93E6C);
GUEST_LABEL(loc_93E70);
GUEST_LABEL(loc_93E68);
GUEST_LABEL(loc_229D00);
GUEST_LABEL(loc_229D04);
GUEST_LABEL(loc_229CF4);
GUEST_LABEL(loc_229FC4);
GUEST_LABEL(loc_229FA4);
GUEST_LABEL(loc_1163BD);
extern unsigned char guest_voices_enabled;
GUEST_LABEL(loc_92F8B);
GUEST_LABEL(loc_284F23);
GUEST_LABEL(loc_92F8E);
GUEST_LABEL(loc_92F54);
GUEST_LABEL(loc_949E4);
GUEST_LABEL(loc_229C78);
GUEST_LABEL(loc_90494);
GUEST_LABEL(loc_90A60);
GUEST_LABEL(loc_229D18);
GUEST_LABEL(loc_678E8);
GUEST_LABEL(loc_67BF0);
GUEST_LABEL(loc_673AC);
GUEST_LABEL(loc_67C54);
GUEST_LABEL(loc_682AC);
GUEST_LABEL(loc_5616C);
GUEST_LABEL(loc_560F4);
GUEST_LABEL(loc_53538);
GUEST_LABEL(loc_358D0);
GUEST_LABEL(loc_3625C);
GUEST_LABEL(loc_36090);
GUEST_LABEL(loc_23468);
GUEST_LABEL(loc_28034);
GUEST_LABEL(loc_27D24);
GUEST_LABEL(loc_51178);
GUEST_LABEL(loc_36010);
GUEST_LABEL(loc_51D50);
GUEST_LABEL(loc_53708);
GUEST_LABEL(loc_5C0EC);
GUEST_LABEL(loc_5C16C);
GUEST_LABEL(loc_5C144);
GUEST_LABEL(loc_5CE08);
GUEST_LABEL(loc_5C8A0);
GUEST_LABEL(loc_758AD);
GUEST_LABEL(loc_75FE3);
static void *const guest_micky_ptrs[] = {
    gl_loc_95678,    /*  0 variable: the frame (320x200) */
    gl_loc_93E6C,    /*  1 variable: the dialog work picture (228 a row) */
    gl_loc_93E70,    /*  2 variable: the portrait sheet of the speaker (148 a row) */
    gl_loc_93E68,    /*  3 variable: the empty dialog panel (216 a row, 80 rows) */
    gl_loc_229D00,   /*  4 pointer x */
    gl_loc_229D04,   /*  5 pointer y */
    gl_loc_229CF4,   /*  6 buttons (1 left, 2 right) */
    gl_loc_229FC4,   /*  7 cash */
    gl_loc_229FA4,   /*  8 day number */
    gl_loc_1163BD,   /*  9 option: text with speech */
    &guest_voices_enabled, /* 10 option: voices */
    gl_loc_92F8B,    /* 11 a recording is loaded for the next talk */
    gl_loc_284F23,   /* 12 kind of the recording (0 = one piece) */
    gl_loc_92F8E,    /* 13 its phase */
    gl_loc_92F54,    /* 14 variable: the open save file */
    gl_loc_949E4,    /* 15 line heights of the three letterings (dword each) */
    gl_loc_229C78,   /* 16 variable: first node of the base stock */
    gl_loc_90494,    /* 17 an empty text */
    gl_loc_90A60,    /* 18 an empty picture name (finance panel redraw) */
    gl_loc_229D18,   /* 19 last file result */
    gl_loc_678E8,    /* 20 input poll (eax) */
    gl_loc_67BF0,    /* 21 pointer off */
    gl_loc_673AC,    /* 22 pointer on */
    gl_loc_67C54,    /* 23 wait for the button to be released */
    gl_loc_682AC,    /* 24 pointer limits (eax x1, edx y1, ebx x2, ecx y2) */
    gl_loc_5616C,    /* 25 key waiting? */
    gl_loc_560F4,    /* 26 read key */
    gl_loc_53538,    /* 27 random(eax) */
    gl_loc_358D0,    /* 28 text (eax text, edx picture, ebx row, ecx x; y, centred, colour, shadow, lettering, 0x12c) */
    gl_loc_3625C,    /* 29 text in a column (eax text, edx colour, ebx colour 2, ecx picture; row, x, y, width, centred, lettering, line height, flag) */
    gl_loc_36090,    /* 30 number (eax value, edx places, ebx picture, ecx row; x, y, colour, shadow, lettering, 0x12c) */
    gl_loc_23468,    /* 31 item picture into the work picture (al picture, edx x, ebx y) */
    gl_loc_28034,    /* 32 talking face (eax x, edx y, ebx ms, cl 0; 1, text, 0) */
    gl_loc_27D24,    /* 33 message box (eax text) */
    gl_loc_51178,    /* 34 work out the balance */
    gl_loc_36010,    /* 35 finance panel numbers (eax name, edx picture, ebx row, ecx first; last) */
    gl_loc_51D50,    /* 36 add an item record to the base stock (eax record, edx 0) */
    gl_loc_53708,    /* 37 complete a new item record (eax record, dl 0, bl 2) */
    gl_loc_5C0EC,    /* 38 open a speech archive (eax path) */
    gl_loc_5C16C,    /* 39 find an entry in it (eax name) */
    gl_loc_5C144,    /* 40 close it */
    gl_loc_5CE08,    /* 41 stop the speech */
    gl_loc_5C8A0,    /* 42 button click sound */
    gl_loc_758AD,    /* 43 read (eax buffer, edx size, ebx count, ecx file) */
    gl_loc_75FE3,    /* 44 write (same) */
};

/* The registers of the hook that is running (the game routines below get its esi, edi, ebp). */
static HookRegs micky_regs;

/* Calls a game routine with its register arguments; the stack arguments are given in the order
 * the game pushes them (the first one ends up highest). Returns eax. (Once micky_guest in
 * patch-micky.ps1.) */
static unsigned micky_guest(void *routine, unsigned eax, unsigned edx, unsigned ebx, unsigned ecx, unsigned count, ...)
{
    uint32_t args[16];
    va_list list;
    va_start(list, count);
    for (unsigned i = 0; i < count && i < 16; ++i) args[count - 1 - i] = va_arg(list, unsigned);
    va_end(list);
    HookRegs g = micky_regs;
    g.eax = eax;
    g.edx = edx;
    g.ebx = ebx;
    g.ecx = ecx;
    host_guest_call(&g, guest_addr(routine), count, args);
    return g.eax;
}
enum {
    P_FRAME, P_WORK, P_SHEET, P_PANEL, P_MX, P_MY, P_BUTTONS, P_CASH, P_DAY, P_OPT_TEXT, P_OPT_VOICES,
    P_REC, P_REC_KIND, P_REC_PHASE, P_SAVEFILE, P_LINEH, P_STOCK, P_EMPTY, P_NONAME, P_FILERESULT,
    F_POLL, F_PTR_OFF, F_PTR_ON, F_RELEASE, F_LIMITS, F_KEY, F_GETKEY, F_RANDOM, F_TEXT, F_COLUMN,
    F_NUMBER, F_ITEMPIC, F_TALK, F_MESSAGE, F_BALANCE, F_FINANCE, F_STOCK_ADD, F_RECORD, F_ARCHIVE,
    F_ENTRY, F_ARCHIVE_CLOSE, F_SPEECH_STOP, F_CLICK, F_READ, F_WRITE
};
#define U(x)      ((unsigned)(uintptr_t)(x))
#define GP(i)     (guest_micky_ptrs[i])
#define V32(i)    (*(int *)GP(i))
#define V8(i)     (*(unsigned char *)GP(i))
#define VP(i)     ((unsigned char *)guest_ptr(*(uint32_t *)GP(i)))   /* a pointer variable of the game (32 bits) */
#define VP_SET(i, p) (*(uint32_t *)GP(i) = guest_addr(p))
#define G(f, a, d, b, c) micky_guest(GP(f), U(a), U(d), U(b), U(c), 0)

enum { FrameRow = 320, WorkRow = 228, SheetRow = 148, SheetRows = 69, PanelW = 216, PanelH = 120,
       PanelX = 52, PanelY = 13,           /* Deadly Games: (52,37) on its preparation screen */
       DialogX = 52, DialogY = 37, DialogH = 80, DialogRow = 216,
       FaceX = 8, FaceY = 7, FaceW = 56, FaceH = 50,
       BoxX = 69, BoxY = 6 };

static void pointer_off(void) { G(F_PTR_OFF, 0, 0, 0, 0); }
static void pointer_on(void)  { G(F_PTR_ON, 0, 0, 0, 0); }

/* text at (x,y) of a picture; centred: x is the middle */
static void draw_text(const char *text, unsigned char *picture, int row, int x, int y, int centred, int colour, int shadow, int lettering)
{
    micky_guest(GP(F_TEXT), U(text), U(picture), U(row), U(x), 6, 0x12c, lettering, shadow, colour, centred, y);
}

static void draw_number(int value, int places, unsigned char *picture, int row, int x, int y, int colour, int shadow, int lettering)
{
    micky_guest(GP(F_NUMBER), U(value), U(places), U(picture), U(row), 6, 0x12c, lettering, shadow, colour, y, x);
}

/* text broken into lines of a column */
static void draw_column(const char *text, int colour, int colour2, unsigned char *picture, int row, int x, int y, int width,
                        int centred, int lettering, int line_height, int flag)
{
    micky_guest(GP(F_COLUMN), U(text), U(colour), U(colour2), U(picture), 8, flag, line_height, lettering, centred, width, y, x, row);
}

static int line_height(int lettering) { return ((int *)GP(P_LINEH))[lettering]; }

/* ---- small things -------------------------------------------------------------------------- */

static int test_force, test_rival = -1, test_wait = -1, test_bid;
static unsigned test_seed, test_seeded;

static int rnd(int n)
{
    if (n <= 0) return 0;
    if (test_seeded) {
        test_seed = test_seed * 1103515245u + 12345u;
        return (int)((test_seed >> 16) % (unsigned)n);
    }
    return (int)G(F_RANDOM, n, 0, 0, 0);
}

/* The step amounts move in, by size [loc_376A8]; every amount Micky names is a multiple of it,
 * which is what makes it speakable. */
static int amount_step(int amount)
{
    return amount < 500 ? 5 : amount < 1000 ? 10 : amount < 2500 ? 25 : amount < 5000 ? 50 : amount < 10000 ? 100 : 500;
}

static int round_to(int value, int step)
{
    return value % step ? (value + step / 2) / step * step : value;
}

static int round_amount(int value)
{
    value = round_to(value, amount_step(value));
    return value < 5 ? 5 : value > 65000 ? 65000 : value;
}

static unsigned char *read_file(const char *path, size_t *size)
{
    FILE *file = fopen(path, "rb");
    if (!file) return NULL;
    unsigned char *data = NULL;
    long length = -1;
    if (fseek(file, 0, SEEK_END) == 0) length = ftell(file);
    if (length >= 0 && length < 0x2000000L && fseek(file, 0, SEEK_SET) == 0) {
        data = malloc((size_t)length + 1);
        if (data && fread(data, 1, (size_t)length, file) != (size_t)length) { free(data); data = NULL; }
    }
    fclose(file);
    if (data) { data[length] = 0; *size = (size_t)length; }
    return data;
}

static int data_path(char out[HOST_MAX_PATH], const char *name)
{
    const char *folder = HostModsDataDir();
    return folder && host_snprintf(out, HOST_MAX_PATH, "%s" HOST_SEP "%s", folder, name) >= 0;
}

/* ---- JSON (just enough for the three data files) --------------------------------------------- */

typedef struct Json {
    char type;                      /* o a s n t f 0 */
    const char *text; size_t length;   /* string: the raw characters between the quotes */
    double number;
    const char *key; size_t key_length;
    struct Json *child, *next;
} Json;
typedef struct { const char *at, *end; Json *nodes; size_t used, room; int failed; } JsonFile;

static Json *json_node(JsonFile *f, char type)
{
    if (f->used == f->room) { f->failed = 1; return NULL; }
    Json *node = &f->nodes[f->used++];
    memset(node, 0, sizeof *node);
    node->type = type;
    return node;
}

static void json_space(JsonFile *f)
{
    while (f->at < f->end && (*f->at == ' ' || *f->at == '\t' || *f->at == '\r' || *f->at == '\n')) ++f->at;
}

static int json_raw_string(JsonFile *f, const char **text, size_t *length)
{
    if (f->at >= f->end || *f->at != '"') return 0;
    const char *start = ++f->at;
    while (f->at < f->end && *f->at != '"') f->at += *f->at == '\\' ? 2 : 1;
    if (f->at >= f->end) return 0;
    *text = start;
    *length = (size_t)(f->at - start);
    ++f->at;
    return 1;
}

static Json *json_value(JsonFile *f, int depth)
{
    json_space(f);
    if (f->at >= f->end || depth > 16) { f->failed = 1; return NULL; }
    char c = *f->at;
    if (c == '{' || c == '[') {
        Json *node = json_node(f, c == '{' ? 'o' : 'a');
        Json **link = node ? &node->child : NULL;
        char close = c == '{' ? '}' : ']';
        ++f->at;
        json_space(f);
        if (f->at < f->end && *f->at == close) { ++f->at; return node; }
        while (node && !f->failed) {
            const char *key = NULL;
            size_t key_length = 0;
            json_space(f);
            if (c == '{') {
                if (!json_raw_string(f, &key, &key_length)) { f->failed = 1; break; }
                json_space(f);
                if (f->at >= f->end || *f->at != ':') { f->failed = 1; break; }
                ++f->at;
            }
            Json *value = json_value(f, depth + 1);
            if (!value) break;
            value->key = key;
            value->key_length = key_length;
            *link = value;
            link = &value->next;
            json_space(f);
            if (f->at < f->end && *f->at == ',') { ++f->at; continue; }
            if (f->at < f->end && *f->at == close) { ++f->at; return node; }
            f->failed = 1;
        }
        return NULL;
    }
    if (c == '"') {
        Json *node = json_node(f, 's');
        if (!node || !json_raw_string(f, &node->text, &node->length)) { f->failed = 1; return NULL; }
        return node;
    }
    if (f->end - f->at >= 4 && memcmp(f->at, "true", 4) == 0) { f->at += 4; return json_node(f, 't'); }
    if (f->end - f->at >= 5 && memcmp(f->at, "false", 5) == 0) { f->at += 5; return json_node(f, 'f'); }
    if (f->end - f->at >= 4 && memcmp(f->at, "null", 4) == 0) { f->at += 4; return json_node(f, '0'); }
    char *after = NULL;
    double number = strtod(f->at, &after);
    if (after == f->at) { f->failed = 1; return NULL; }
    f->at = after;
    Json *node = json_node(f, 'n');
    if (node) node->number = number;
    return node;
}

/* Reads data\<name>; NULL (with a message) when it is missing or not JSON. *keep is freed by the caller. */
static Json *json_read(const char *name, unsigned char **keep, Json **nodes)
{
    char path[HOST_MAX_PATH];
    size_t size = 0;
    *keep = NULL;
    *nodes = NULL;
    if (!data_path(path, name) || (*keep = read_file(path, &size)) == NULL) {
        fprintf(stderr, "Micky: %s is missing in the data folder\n", name);
        return NULL;
    }
    JsonFile f = { (const char *)*keep, (const char *)*keep + size, NULL, 0, size / 2 + 16, 0 };
    if (size >= 3 && memcmp(*keep, "\xEF\xBB\xBF", 3) == 0) f.at += 3;
    *nodes = f.nodes = malloc(f.room * sizeof(Json));
    Json *root = f.nodes ? json_value(&f, 0) : NULL;
    if (!root || f.failed) {
        fprintf(stderr, "Micky: %s cannot be read as JSON (near character %u)\n", name, (unsigned)(f.at - (const char *)*keep));
        return NULL;
    }
    return root;
}

static const Json *json_get(const Json *object, const char *key)
{
    size_t length = strlen(key);
    if (!object || object->type != 'o') return NULL;
    for (const Json *m = object->child; m; m = m->next)
        if (m->key_length == length && memcmp(m->key, key, length) == 0) return m;
    return NULL;
}

static int json_int(const Json *value, int fallback)
{
    if (!value) return fallback;
    if (value->type == 'n') return (int)value->number;
    if (value->type == 't') return 1;
    if (value->type == 'f') return 0;
    return fallback;
}

/* A string without its escapes, as plain characters. */
static void json_text(const Json *value, char *out, size_t room)
{
    size_t n = 0;
    if (value && value->type == 's')
        for (size_t i = 0; i < value->length && n + 1 < room; ++i) {
            char c = value->text[i];
            if (c == '\\' && i + 1 < value->length) {
                c = value->text[++i];
                if (c == 'n') c = ' ';
                else if (c == 't') c = ' ';
                else if (c == 'u' && i + 4 < value->length) {
                    char hex[5] = { value->text[i + 1], value->text[i + 2], value->text[i + 3], value->text[i + 4], 0 };
                    unsigned long code = strtoul(hex, NULL, 16);
                    c = code == 0x2019 || code == 0x2018 ? '\'' : code < 256 ? (char)code : '?';
                    i += 4;
                }
            }
            out[n++] = c;
        }
    out[n] = 0;
}

/* ---- pictures (indexed PNG: pixel value = colour number) ------------------------------------- */

typedef struct { int width, height; unsigned char *pixels; } Picture;
enum { PicPanel, PicBox, PicPortrait, PicOffer, PicOfferDown, PicCancel, PicCancelDown, PicArrow, PicArrowDown,
       PicLeft, PicRight, PicField, PicFieldEnd, PicDither,
       PicSell, PicSellDown, PicHaggle, PicAccept, PicAcceptDown, PicBrush, PictureCount, PicFirstSelling = PicSell };
static const struct { const char *file; int width, height; } picture_files[PictureCount] = {
    { "panel.png", 216, 120 }, { "box.png", 140, 81 }, { "portrait.png", 148, 69 },
    { "button-offer.png", 44, 15 }, { "button-offer-pressed.png", 44, 15 },
    { "button-cancel.png", 44, 15 }, { "button-cancel-pressed.png", 44, 15 },
    { "arrow-button.png", 20, 16 }, { "arrow-button-pressed.png", 20, 16 },
    { "arrow-left.png", 14, 10 }, { "arrow-right.png", 12, 10 },
    { "amount-field.png", 38, 16 }, { "amount-field-end.png", 28, 16 }, { "disabled-dither.png", 18, 16 },
    /* selling to him */
    { "button-offer_small.png", 20, 15 }, { "button-offer-pressed_small.png", 20, 15 }, { "haggle.png", 100, 30 },
    { "button-accept.png", 50, 15 }, { "button-accept-pressed.png", 50, 15 }, { "haggle-arrows.png", 40, 16 },
};
static Picture pictures[PictureCount];
static int selling_art;   /* the pictures of the selling side are there */

static int load_pictures(void)
{
    int good = 1;
    selling_art = 1;
    for (int i = 0; i < PictureCount && good; ++i) {
        char name[64], path[HOST_MAX_PATH];
        HostPngInfo info;
        unsigned w = 0, h = 0;
        const char *problem = "cannot be read as a PNG";
        host_snprintf(name, sizeof name, "micky" HOST_SEP "%s", picture_files[i].file);
        good = 0;
        if (data_path(path, name) && HostInterfacePngInfo(path, &info)) {
            w = info.width;
            h = info.height;
            if (!host_png_is_indexed8(&info)) problem = "is not an indexed (palette) PNG";
            else if ((int)w != picture_files[i].width || (int)h != picture_files[i].height) problem = "has the wrong size";
            else if ((pictures[i].pixels = malloc(w * h)) != NULL &&
                     HostInterfacePngDecode(path, HOST_PNG_INDEX8, pictures[i].pixels, (size_t)w * h, &info)) {
                pictures[i].width = (int)w;
                pictures[i].height = (int)h;
                good = 1;
            }
        }
        if (!good && i >= PicFirstSelling) {
            fprintf(stderr, "Micky: data\\micky\\%s %s (%u x %u); he does not buy\n", picture_files[i].file, problem, w, h);
            selling_art = 0;
            good = 1;
        } else if (!good) fprintf(stderr, "Micky: data\\micky\\%s %s (%u x %u); he stays away\n", picture_files[i].file, problem, w, h);
    }
    return good;
}

/* ---- data ---------------------------------------------------------------------------------- */

enum { RuleOne, RuleStack, RuleAmmo, MaxRows = 160, MaxLines = 6, LineCount = 211, History = 10 };
static struct {
    int tried, usable, setting, enabled, chance, first_day, delay_min, delay_max, ammo_percent;
    int buys_chance, sell_offer, sell_limit_min, sell_limit_max, no_demand;   /* selling to him */
    struct { unsigned char item, group, rule, weight; } rows[MaxRows];   /* weight: "chance" 0-100 */
    int row_count;
    int price[256];              /* 0 = never sold */
    unsigned char tier[256];
    int ceiling[16][2], ceiling_count;     /* up to day, highest item price */
    char *lines[LineCount];
} cfg;

/* The settings screen (host-options-screen.c): "micky" changed in the game. Before the data is
 * read, the file (already written) gives the new value. */
void HostMickySetEnabled(int on)
{
    if (cfg.tried) cfg.setting = on != 0;
}

/* Deadly Games, scripted campaign: by mission number; a day of this game is a mission there. */
static const int dg_ceilings[][2] = { { 1, 100 }, { 2, 150 }, { 3, 200 }, { 4, 250 }, { 5, 300 }, { 7, 400 }, { 10, 500 },
                                      { 15, 1000 }, { 20, 1500 }, { 25, 2500 } };

static const char *setting_value(const char *text, const char *key)
{
    const char *p = strstr(text, key);
    if (!p) return NULL;
    p += strlen(key);
    while (*p == ' ' || *p == '\t') ++p;
    if (*p != ':') return NULL;
    ++p;
    while (*p == ' ' || *p == '\t') ++p;
    return p;
}

static void read_setting(const char *folder, const char *name)
{
    char path[HOST_MAX_PATH];
    size_t size = 0;
    if (!folder || !*folder || host_snprintf(path, sizeof path, "%s" HOST_SEP "%s", folder, name) < 0) return;
    unsigned char *text = read_file(path, &size);
    if (!text) return;
    const char *p = setting_value((const char *)text, "\"micky\"");
    if (p) {
        if (*p >= '0' && *p <= '9') cfg.setting = atoi(p) != 0;
        else if (strncmp(p, "true", 4) == 0) cfg.setting = 1;
        else if (strncmp(p, "false", 5) == 0) cfg.setting = 0;
    }
    free(text);
}

static void load_data(void)
{
    if (cfg.tried) return;
    cfg.tried = 1;
    cfg.setting = 1;
    read_setting(HostSettingsDir(), "settings.json");
    read_setting(getenv("JA_WRITE_ROOT"), "ja-settings.json");
    const char *e = getenv("JA_MICKY_FORCE");
    test_force = e && *e && *e != '0';
    if ((e = getenv("JA_MICKY_SEED")) != NULL && *e) { test_seed = strtoul(e, NULL, 10); test_seeded = 1; }
    if ((e = getenv("JA_MICKY_RIVAL")) != NULL && *e) test_rival = atoi(e);
    if ((e = getenv("JA_MICKY_WAIT")) != NULL && *e) test_wait = atoi(e);
    if ((e = getenv("JA_MICKY_BID")) != NULL && *e) test_bid = atoi(e);

    unsigned char *keep = NULL;
    Json *nodes = NULL;
    const Json *root = json_read("micky.json", &keep, &nodes);
    cfg.enabled = 1; cfg.chance = 85; cfg.first_day = 2; cfg.delay_min = 2; cfg.delay_max = 8; cfg.ammo_percent = 75;
    cfg.buys_chance = 85; cfg.sell_offer = 50; cfg.sell_limit_min = 90; cfg.sell_limit_max = 110; cfg.no_demand = 20;
    cfg.ceiling_count = (int)(sizeof dg_ceilings / sizeof dg_ceilings[0]);
    memcpy(cfg.ceiling, dg_ceilings, sizeof dg_ceilings);
    if (root) {
        cfg.enabled = json_int(json_get(root, "enabled"), 1) != 0;
        cfg.chance = json_int(json_get(root, "chancePercent"), 85);
        cfg.first_day = json_int(json_get(root, "firstDay"), 2);
        cfg.ammo_percent = json_int(json_get(root, "ammoAddOnPercent"), 75);
        cfg.buys_chance = json_int(json_get(root, "buysChancePercent"), 85);
        cfg.sell_offer = json_int(json_get(root, "sellOfferPercent"), 50);
        cfg.no_demand = json_int(json_get(root, "sellNoDemandPercent"), 20);
        const Json *limit = json_get(root, "sellLimitPercent");
        if (limit && limit->type == 'a' && limit->child) {
            cfg.sell_limit_min = json_int(limit->child, 90);
            cfg.sell_limit_max = json_int(limit->child->next, cfg.sell_limit_min);
        }
        if (cfg.sell_limit_max < cfg.sell_limit_min) cfg.sell_limit_max = cfg.sell_limit_min;
        const Json *delay = json_get(root, "delaySeconds");
        if (delay && delay->type == 'a' && delay->child) {
            cfg.delay_min = json_int(delay->child, 2);
            cfg.delay_max = json_int(delay->child->next, cfg.delay_min);
        } else if (delay && delay->type == 'n') cfg.delay_min = cfg.delay_max = (int)delay->number;
        if (cfg.delay_min < 0) cfg.delay_min = 0;
        if (cfg.delay_max < cfg.delay_min) cfg.delay_max = cfg.delay_min;
        const Json *stock = json_get(root, "stock");
        for (const Json *row = stock && stock->type == 'a' ? stock->child : NULL; row && cfg.row_count < MaxRows; row = row->next) {
            int item = json_int(json_get(row, "item"), 0), group = json_int(json_get(row, "group"), 0);
            char how[16];
            json_text(json_get(row, "quantity"), how, sizeof how);
            if (item < 1 || item > 254 || group < 0 || group > 2) continue;
            cfg.rows[cfg.row_count].item = (unsigned char)item;
            cfg.rows[cfg.row_count].group = (unsigned char)group;
            cfg.rows[cfg.row_count].rule = (unsigned char)(strcmp(how, "ammo") == 0 ? RuleAmmo : strcmp(how, "stack") == 0 ? RuleStack : RuleOne);
            int weight = json_int(json_get(row, "chance"), 100);
            cfg.rows[cfg.row_count].weight = (unsigned char)(weight < 0 ? 0 : weight > 100 ? 100 : weight);
            ++cfg.row_count;
        }
        const Json *steps = json_get(json_get(root, "priceCeilings"), "steps");
        if (steps && steps->type == 'a') {
            cfg.ceiling_count = 0;
            for (const Json *step = steps->child; step && cfg.ceiling_count < 16; step = step->next)
                if (step->type == 'a' && step->child && step->child->next) {
                    cfg.ceiling[cfg.ceiling_count][0] = json_int(step->child, 0);
                    cfg.ceiling[cfg.ceiling_count][1] = json_int(step->child->next, 0);
                    ++cfg.ceiling_count;
                }
        }
    }
    free(nodes); free(keep);
    if (!root) return;

    root = json_read("items.json", &keep, &nodes);
    int priced = 0;
    const Json *items = json_get(root, "items");
    for (const Json *item = items && items->type == 'a' ? items->child : NULL; item; item = item->next) {
        int id = json_int(json_get(item, "id"), -1), price = json_int(json_get(item, "price"), 0);
        if (id < 1 || id > 254 || price <= 0) continue;
        cfg.price[id] = price > 30000 ? 30000 : price;
        cfg.tier[id] = (unsigned char)json_int(json_get(item, "shopTier"), 0);
        ++priced;
    }
    free(nodes); free(keep);

    char voice_folder[HOST_MAX_PATH];
    HostTextPack *pack = data_path(voice_folder, "voices" HOST_SEP "micky") ? HostTextPackRead(voice_folder) : NULL;
    int lines = 0;
    for (unsigned id = 0; id < LineCount; ++id) {
        const char *text = HostVoiceCue(pack, "MICKY", id);
        if (text && (cfg.lines[id] = host_strdup(text))) ++lines;
    }
    HostTextPackFree(pack);

    int rows = 0;
    for (int i = 0; i < cfg.row_count; ++i) rows += cfg.price[cfg.rows[i].item] > 0 && cfg.rows[i].weight > 0;
    cfg.usable = rows > 0 && lines == LineCount && load_pictures();
    fprintf(stderr, "Micky: %s; setting \"micky\" %d, enabled %d, chance %d %%, from day %d, comes after %d-%d s; "
                    "%d stock rows (%d with a price and a chance), %d priced items, %d of %d lines (%s)\n",
            cfg.usable ? "ready" : "not usable (data missing), he stays away", cfg.setting, cfg.enabled, cfg.chance,
            cfg.first_day, cfg.delay_min, cfg.delay_max, cfg.row_count, rows, priced, lines, LineCount, HostModsDataDir());
}

/* ---- state --------------------------------------------------------------------------------- */

static struct {
    unsigned char met;                 /* visits that counted [loc_2D3EF4] */
    unsigned char history[History];    /* 0 no purchase, 1 bargain, 2 fair, 3 overpaid [loc_2D3D2A] */
    unsigned char patience;            /* how much haggling he still takes [loc_2D3F01] */
    unsigned char stock[256];          /* what he holds of each item, bought from the player [loc_32C130] */
    unsigned char demand[256];         /* what he pays for an item today, % of his valuation; 0 = no use for it [loc_2D3D34] */
} kept;

/* the selling side of one day */
static struct {
    int buys;                  /* he buys today [loc_2D3F0A] */
    int walked;                /* the line he left with; he says it again [loc_2D3EAA] */
    int offered;               /* last holds an item he has turned down */
    unsigned char last[12];    /* [loc_2D3C18] */
} selling;

static struct {
    int present;
    int true_class, priced_class, claimed_class, line_count, firmness, premium, insult;
    int true_value, valuation, asking, reserve;
    struct { unsigned char item, condition, quantity; } line[MaxLines];
} offer;

enum { Idle = -1, Collecting = 0, NextRound = 1, Result = 2, NoBidYet = -1, Rival = 4, Nobody = -1 };
static struct {
    int pending;            /* he is on his way: the panel opens at open_at */
    uint32_t open_at;
    int state;              /* [loc_2D3EC2] */
    uint32_t timer;            /* when the pending step happens [loc_2D3E80] */
    int bid, bidding;       /* the player's bid (NoBidYet until he has answered) and "still in" */
    int held;               /* money held for the bid [loc_2D3E70] */
    int leading, increment, tied, round, winner, deal_class, bid_class;
} visit = { 0, 0, Idle };

static void reset_visit(void)
{
    memset(&visit, 0, sizeof visit);
    visit.state = Idle;
    visit.bid = NoBidYet;
    offer.present = 0;
    memset(&selling, 0, sizeof selling);
}

/* ---- the lot [loc_BB474] ------------------------------------------------------------------- */

static int condition_of(int class)
{
    static const int range[5][2] = { { 1, 30 }, { 31, 60 }, { 61, 80 }, { 81, 95 }, { 96, 100 } };
    if (class < 1 || class > 5) return 100;
    return range[class - 1][0] + rnd(range[class - 1][1] + 1 - range[class - 1][0]);
}

static int price_class(int amount)
{
    return amount >= 1000 ? 1 : amount >= 500 ? 2 : amount >= 250 ? 3 : amount >= 100 ? 4 : 5;
}

/* how many units of a line [loc_BB3D0]; 0 when the item has no row */
static int quantity_of(int item, int row)
{
    if (row < 0)
        for (int i = 0; i < cfg.row_count && row < 0; ++i)
            if (cfg.rows[i].item == item && cfg.rows[i].weight > 0) row = i;   /* chance 0: not sold */
    if (row < 0) return 0;
    if (cfg.rows[row].rule == RuleAmmo) return (rnd(5) + 1) * 5;
    if (cfg.rows[row].rule == RuleStack) return rnd(guest_items[item * 12 + 4]) + 1;
    return 1;
}

static int make_offer(int day)
{
    memset(&offer, 0, sizeof offer);
    int r = rnd(100);
    offer.true_class = r >= 90 ? 5 : r >= 50 ? 4 : r >= 20 ? 3 : r >= 5 ? 2 : 1;
    r = rnd(100);
    offer.priced_class = r >= 5 ? offer.true_class : r >= 2 ? offer.true_class + 1 : offer.true_class - 1;
    if (offer.priced_class > 5) offer.priced_class = 5;
    if (offer.priced_class < 1) offer.priced_class = 1;
    r = rnd(100);
    offer.claimed_class = offer.priced_class + (r >= 30 ? 0 : r >= 10 ? 1 : 2);
    if (offer.claimed_class > 5) offer.claimed_class = 5;
    r = rnd(100);
    int wanted = r >= 95 ? 2 : r >= 50 ? 3 : r >= 25 ? 4 : 5;

    int ceiling = 99999, premium_lot = 0;
    for (int i = 0; i < cfg.ceiling_count; ++i)
        if (day <= cfg.ceiling[i][0]) { ceiling = cfg.ceiling[i][1]; break; }
    if (ceiling >= 250) premium_lot = rnd(100) < 50;

    /* rows that can be picked at all, per group, and the sum of their chances (each row comes up
     * in proportion to its "chance"; all 100 is Deadly Games' even pick) */
    int group_rows[3][MaxRows], group_count[3] = { 0, 0, 0 }, group_weight[3] = { 0, 0, 0 };
    for (int i = 0; i < cfg.row_count; ++i)
        if (cfg.price[cfg.rows[i].item] > 0 && cfg.rows[i].weight > 0) {
            int g = cfg.rows[i].group;
            group_rows[g][group_count[g]++] = i;
            group_weight[g] += cfg.rows[i].weight;
        }
    if (!group_count[0] && !group_count[1] && !group_count[2]) return 0;

    for (int n = 0; n < wanted; ++n) {
        int row = -1, item = 0;
        /* Deadly Games repeats the pick until it fits; with edited data nothing may fit, so the
         * rules are dropped one by one after many tries instead of looping for ever. */
        for (int tries = 0; tries < 3000; ++tries) {
            int group = rnd(3);
            if (!group_count[group]) continue;
            int pick = rnd(group_weight[group]), k = 0;
            while (pick >= cfg.rows[group_rows[group][k]].weight) pick -= cfg.rows[group_rows[group][k++]].weight;
            row = group_rows[group][k];
            item = cfg.rows[row].item;
            int reject = 0;
            if (premium_lot && cfg.tier[item] < 4 && n < wanted - 1 && tries < 1000) reject = 1;
            if (cfg.price[item] > ceiling && tries < 2000) reject = 1;
            if (cfg.rows[row].rule != RuleOne)
                for (int k = 0; k < n; ++k)
                    if (offer.line[k].item == item) reject = 1;
            if (!reject) break;
            row = -1;
        }
        if (row < 0) break;
        offer.line[n].item = (unsigned char)item;
        offer.line[n].quantity = (unsigned char)quantity_of(item, row);
        ++offer.line_count;
        if (cfg.tier[item] >= 4) ++offer.premium;
    }
    if (!offer.line_count) return 0;
    wanted = offer.line_count;

    /* thrown in: ammunition for a gun, a detonator for explosives */
    for (int n = 0; n < wanted && offer.line_count < MaxLines; ++n) {
        int item = offer.line[n].item, extra = 0;
        /* the weapon table has rows for the original guns and blades (1-16) and for added items */
        if ((item <= 16 || item >= 136) && guest_weapons[item * 6] && guest_weapons[item * 6 + 1]) extra = guest_weapons[item * 6 + 1];
        else if (item == 33 || item == 34) extra = 64;   /* plastic explosive, explosives -> detonator */
        if (!extra || rnd(100) >= cfg.ammo_percent) continue;
        int quantity = cfg.price[extra] > 0 ? quantity_of(extra, -1) : 0;
        if (!quantity) continue;   /* not in his table or without a price: he does not sell it */
        offer.line[offer.line_count].item = (unsigned char)extra;
        offer.line[offer.line_count].quantity = (unsigned char)quantity;
        ++offer.line_count;
    }

    int value[MaxLines];
    for (int n = 0; n < offer.line_count; ++n) {
        int item = offer.line[n].item, true_cond = 100, priced_cond = 100, claimed_cond = 100;
        if (guest_items[item * 12 + 8]) {   /* the item has a condition */
            true_cond = condition_of(offer.true_class);
            priced_cond = offer.priced_class == offer.true_class ? true_cond : condition_of(offer.priced_class);
            claimed_cond = offer.claimed_class == offer.priced_class ? priced_cond : condition_of(offer.claimed_class);
        }
        offer.line[n].condition = (unsigned char)true_cond;
        int base = offer.line[n].quantity * cfg.price[item];
        /* cheaper when he holds some of it himself (bought from the player): 10 % per unit for the
         * dearest price class down to 2 %, never below a fifth */
        if (kept.stock[item] && base > 0) {
            int percent = 100 - kept.stock[item] * 10 / price_class(base);
            if (percent < 20) percent = 20;
            fprintf(stderr, "Micky lot: he holds %d of item %d, its line costs %d %% (%d -> %d)\n", kept.stock[item], item, percent, base, base * percent / 100);
            base = base * percent / 100;
        }
        value[n] = base * (true_cond > 20 ? true_cond : 20) / 100;
        offer.true_value += value[n];
        offer.valuation += base * (priced_cond > 20 ? priced_cond : 20) / 100;
        offer.asking += base * (claimed_cond > 20 ? claimed_cond : 20) / 100;
    }
    for (int a = 0; a + 1 < offer.line_count; ++a)       /* dearest first */
        for (int b = a + 1; b < offer.line_count; ++b)
            if (value[b] > value[a]) {
                int v = value[a]; value[a] = value[b]; value[b] = v;
                unsigned char t[3];
                memcpy(t, &offer.line[a], 3); memcpy(&offer.line[a], &offer.line[b], 3); memcpy(&offer.line[b], t, 3);
            }

    r = rnd(100);
    if (offer.asking > offer.valuation) offer.firmness = r >= 85 ? 0 : r >= 55 ? 1 : r >= 15 ? 2 : 3;
    else offer.firmness = r >= 75 ? 0 : 3;
    offer.insult = rnd(7) * 5 + 30;
    if (offer.firmness == 0) {
        int percent = rnd(40) + 50;
        offer.reserve = offer.valuation * percent / 100;
        if (percent < offer.insult) offer.insult = percent;
    } else if (offer.firmness == 1) offer.reserve = offer.valuation;
    else if (offer.firmness == 2) offer.reserve = offer.valuation + rnd(offer.asking - offer.valuation);
    else offer.reserve = offer.asking;
    offer.true_value = round_amount(offer.true_value);
    offer.valuation = round_amount(offer.valuation);
    offer.asking = round_amount(offer.asking);
    offer.reserve = round_amount(offer.reserve);
    offer.present = 1;

    fprintf(stderr, "Micky lot: classes true %d priced %d claimed %d, ceiling %d, premium lot %d; true value %d, his valuation %d, "
                    "asking %d, reserve %d, firmness %d, insult below %d %%\n",
            offer.true_class, offer.priced_class, offer.claimed_class, ceiling, premium_lot, offer.true_value,
            offer.valuation, offer.asking, offer.reserve, offer.firmness, offer.insult);
    for (int n = 0; n < offer.line_count; ++n)
        fprintf(stderr, "Micky lot line %d: item %d (%.15s) x %d, condition %d, price %d, tier %d\n", n + 1, offer.line[n].item,
                guest_item_names + offer.line[n].item * 15, offer.line[n].quantity, offer.line[n].condition,
                cfg.price[offer.line[n].item], cfg.tier[offer.line[n].item]);
    return 1;
}

/* ---- speech -------------------------------------------------------------------------------- */

/* The samples of an 8-bit mono WAV file of the data folder, or NULL. */
static unsigned char *read_wav(const char *path, size_t *size)
{
    size_t length = 0;
    unsigned char *file = read_file(path, &length);
    if (!file) return NULL;
    if (length >= 12 && memcmp(file, "RIFF", 4) == 0 && memcmp(file + 8, "WAVE", 4) == 0) {
        int format_ok = 0;
        for (size_t at = 12; at + 8 <= length;) {
            size_t chunk = file[at + 4] | (file[at + 5] << 8) | (file[at + 6] << 16) | ((size_t)file[at + 7] << 24);
            if (chunk > length - at - 8) chunk = length - at - 8;
            if (memcmp(file + at, "fmt ", 4) == 0 && chunk >= 16)
                format_ok = file[at + 8] == 1 && file[at + 9] == 0 && file[at + 10] == 1 && file[at + 22] == 8;
            else if (memcmp(file + at, "data", 4) == 0 && format_ok && chunk) {
                memmove(file, file + at + 8, chunk);
                *size = chunk;
                return file;
            }
            at += 8 + chunk + (chunk & 1);
        }
    }
    fprintf(stderr, "Micky: %s is not an 8-bit mono WAV file\n", path);
    free(file);
    return NULL;
}

static unsigned char *say_samples;
static size_t say_size, say_room;
static char say_files[400];
static unsigned say_pieces[16], say_piece_count;
void HostPrepareHdSpeech(const unsigned char *legacy, unsigned length, const unsigned *pieces, unsigned count);

static int say_add(const char *name)
{
    size_t size = 0;
    char folder[HOST_MAX_PATH], path[HOST_MAX_PATH], localized[HOST_MAX_PATH];
    if (!data_path(folder, "voices" HOST_SEP "micky") || !HostPathJoin(path, sizeof path, folder, name))
        return 0;
    const char *chosen = HostLocalizedAssetPath(folder, path, localized, sizeof localized);
    unsigned char *samples = read_wav(chosen, &size);
    if (!samples && chosen != path) samples = read_wav(path, &size);
    if (!samples && data_path(folder, "micky") && HostPathJoin(path, sizeof path, folder, name))
        samples = read_wav(path, &size);
    if (!samples) return 0;
    if (say_size + size > say_room) {
        say_room = (say_size + size) * 2;
        say_samples = realloc(say_samples, say_room);
    }
    if (say_samples) {
        memcpy(say_samples + say_size, samples, size);
        say_size += size;
        if (say_piece_count < sizeof say_pieces / sizeof say_pieces[0])
            say_pieces[say_piece_count] = (unsigned)size;
        ++say_piece_count;
        if (say_files[0]) host_strcat(say_files, sizeof say_files, " + ");
        host_strcat(say_files, sizeof say_files, name);
    }
    free(samples);
    return 1;
}

/* The amount in the pieces Micky has recordings of [loc_34530, loc_39774]: thousands, hundreds,
 * the rest; "and" before the rest of an amount above 1000 that is not a multiple of 100. */
static void say_amount(int amount)
{
    char name[64];
    int with_and = amount > 1000 && amount % 100;
    while (amount > 0) {
        int piece = amount <= 100 || (amount % 100 == 0 && amount <= 1000) ? amount
                  : amount < 1000 ? amount - amount % 100 : amount - amount % 1000;
        amount -= piece;
        host_snprintf(name, sizeof name, "amounts" HOST_SEP "%d.wav", piece);
        say_add(name);
        if (with_and && amount > 0 && amount < 100) say_add("amounts" HOST_SEP "and.wav");
    }
}

/* Builds the recording of a line and hands it to the game's speech path. 1 = the game has it. */
static int speech_prepare(int line, int amount)
{
    char name[64], path[HOST_MAX_PATH], folder[HOST_MAX_PATH];
    const char *root = getenv("JA_WRITE_ROOT");
    say_size = 0;
    say_piece_count = 0;
    say_files[0] = 0;
    if (!V8(P_OPT_VOICES) || !root || !*root) return 0;
    host_snprintf(name, sizeof name, "speech" HOST_SEP "%d.wav", line);
    if (!say_add(name)) {
        host_snprintf(name, sizeof name, "speech" HOST_SEP "%dA.wav", line);
        say_add(name);
        if (amount > 0) say_amount(amount);
        host_snprintf(name, sizeof name, "speech" HOST_SEP "%dB.wav", line);
        say_add(name);
    }
    if (!say_size || !say_samples) return 0;

    /* a speech archive with one entry: header place, one place, the samples */
    unsigned char head[64];
    unsigned long values[4] = { 2, 2, 64, (unsigned long)say_size };
    memset(head, 0, sizeof head);
    strcpy((char *)head, "SAY");
    memcpy(head + 16, &values[0], 4);
    memcpy(head + 20, &values[1], 4);
    strcpy((char *)head + 32, "SAY.8");
    memcpy(head + 48, &values[2], 4);
    memcpy(head + 52, &values[3], 4);
    G(F_ARCHIVE_CLOSE, 0, 0, 0, 0);
    if (host_snprintf(folder, sizeof folder, "%s" HOST_SEP "MIC", root) < 0 ||
        host_snprintf(path, sizeof path, "%s" HOST_SEP "SAY", folder) < 0) return 0;
    host_mkdir(root);
    host_mkdir(folder);
    FILE *file = fopen(path, "wb");
    int written = 0;
    if (file) {
        written = fwrite(head, 1, sizeof head, file) == sizeof head && fwrite(say_samples, 1, say_size, file) == say_size;
        if (fclose(file) != 0) written = 0;
    }
    if (!written) { fprintf(stderr, "Micky: could not write %s\n", path); return 0; }
    G(F_ARCHIVE, "MIC\\SAY", 0, 0, 0);
    G(F_ENTRY, "SAY.8", 0, 0, 0);
    if (V32(P_FILERESULT) != 0) { fprintf(stderr, "Micky: the game could not open the recording (%d)\n", V32(P_FILERESULT)); return 0; }
    if (say_piece_count <= sizeof say_pieces / sizeof say_pieces[0])
        HostPrepareHdSpeech(say_samples, (unsigned)say_size, say_pieces, say_piece_count);
    return 1;
}

/* ---- drawing ------------------------------------------------------------------------------- */

static unsigned char work_picture[WorkRow * 128];   /* the panel is put together here (228 a row) */
static unsigned char under[FrameRow * 200];         /* the frame under the open panel */
static unsigned char *game_work;                    /* the game's own work picture while ours is in */
static int open_x, open_y, open_w, open_h;

static void put(const Picture *p, unsigned char *to, int row, int x, int y, int skip_zero)
{
    for (int j = 0; j < p->height; ++j)
        for (int i = 0; i < p->width; ++i) {
            unsigned char c = p->pixels[j * p->width + i];
            if (c || !skip_zero) to[(y + j) * row + x + i] = c;
        }
}

static void fill(unsigned char *to, int row, int x, int y, int w, int h, int colour)
{
    for (int j = 0; j < h; ++j) memset(to + (y + j) * row + x, colour, (size_t)w);
}

/* Micky's portrait sheet into the game's speaker sheet, and his face into a work picture. */
static void put_face(unsigned char *work)
{
    memcpy(VP(P_SHEET), pictures[PicPortrait].pixels, SheetRow * SheetRows);
    for (int j = 0; j < FaceH; ++j)
        memcpy(work + (FaceY + j) * WorkRow + FaceX, pictures[PicPortrait].pixels + j * SheetRow, FaceW);
    draw_text(HostText("STR_JAP_MICKY_NAME", "Micky"), work, WorkRow, 0x24, 0x3c, 1, 0x2a, 3, 2);
}

/* a work picture's panel onto the frame (pointer off around it) */
static void show(const unsigned char *work, int x, int y, int w, int h)
{
    unsigned char *frame = VP(P_FRAME);
    pointer_off();
    for (int j = 0; j < h; ++j) memcpy(frame + (y + j) * FrameRow + x, work + j * WorkRow, (size_t)w);
    pointer_on();
}

static void open_area(int x, int y, int w, int h)
{
    unsigned char *frame = VP(P_FRAME);
    G(F_LIMITS, 0, 0, 0x13f, 0xc7);
    pointer_off();
    for (int j = 0; j < h; ++j) memcpy(under + j * FrameRow, frame + (y + j) * FrameRow + x, (size_t)w);
    pointer_on();
    open_x = x; open_y = y; open_w = w; open_h = h;
}

static void close_area(void)
{
    unsigned char *frame = VP(P_FRAME);
    pointer_off();
    for (int j = 0; j < open_h; ++j) memcpy(frame + (open_y + j) * FrameRow + open_x, under + j * FrameRow, (size_t)open_w);
    pointer_on();
}

enum { ButtonCancel, ButtonOffer, ButtonLeft, ButtonRight, ButtonCount };
static const struct { int x, y, w, h, up, down; } buttons[ButtonCount] = {
    { 6, 97, 44, 15, PicCancel, PicCancelDown }, { 165, 97, 44, 15, PicOffer, PicOfferDown },
    { 63, 97, 20, 16, PicArrow, PicArrowDown }, { 134, 97, 20, 16, PicArrow, PicArrowDown },
};

static void draw_button(int button, int down)
{
    put(&pictures[down ? buttons[button].down : buttons[button].up], work_picture, WorkRow, buttons[button].x, buttons[button].y, 0);
    if (button == ButtonLeft) put(&pictures[PicLeft], work_picture, WorkRow, buttons[button].x + 4, buttons[button].y + 3, 1);
    if (button == ButtonRight) put(&pictures[PicRight], work_picture, WorkRow, buttons[button].x + 3, buttons[button].y + 3, 1);
}

/* the four buttons greyed out while he talks [loc_31D80]: the pattern, its colour 27 drawn as 112 */
static void grey_buttons(void)
{
    const Picture *pattern = &pictures[PicDither];
    for (int b = 0; b < ButtonCount; ++b)
        for (int j = 0; j < buttons[b].h && j < pattern->height; ++j)
            for (int i = 0; i < buttons[b].w; ++i) {
                unsigned char c = pattern->pixels[j * pattern->width + i % pattern->width];
                if (c) work_picture[(buttons[b].y + j) * WorkRow + buttons[b].x + i] = (unsigned char)(c == 27 ? 112 : c);
            }
}

/* the amount field between the arrows [loc_371A8] */
static void draw_amount(int amount)
{
    put(&pictures[PicField], work_picture, WorkRow, 0x57, 0x61, 1);
    put(&pictures[PicFieldEnd], work_picture, WorkRow, 0x57 + 15, 0x61, 1);
    draw_text("$", work_picture, WorkRow, 0x57 + 2, 0x61 + 2, 0, 0x28, 1, 2);
    draw_number(amount, 5, work_picture, WorkRow, 0x57 + 9, 0x61 + 2, 0x28, 1, 2);
}

/* the lot in the box: picture, name, count [loc_BAF14] */
static void draw_lot(void)
{
    put(&pictures[PicBox], work_picture, WorkRow, BoxX, BoxY, 0);
    for (int n = 0; n < offer.line_count; ++n) {
        static char name[16];
        int item = offer.line[n].item, quantity = offer.line[n].quantity;
        int x = 0x48 + n % 3 * 0x2c, y = 0xc + n / 3 * 0x28;
        G(F_ITEMPIC, guest_items[item * 12 + 2], x, y, 0);
        memcpy(name, guest_item_names + item * 15, 15);
        name[15] = 0;
        draw_column(name, 0x27, 0xfe, work_picture, WorkRow, x + 0x14, y + 19, 0x28, 1, 0, line_height(0) - 1, 0);
        if (quantity > 1) {
            if (quantity > 9) {
                fill(work_picture, WorkRow, x + 0x19, y + 9, 13, 9, 0);
                fill(work_picture, WorkRow, x + 0x1a, y + 10, 11, 7, 0x72);
            } else {
                fill(work_picture, WorkRow, x + 0x1d, y + 9, 9, 9, 0);
                fill(work_picture, WorkRow, x + 0x1e, y + 10, 7, 7, 0x72);
            }
            draw_number(quantity, 2, work_picture, WorkRow, x + 0x1c, y + 11, 0x27, 1, 0);
        }
    }
}

static void refresh_money(void)
{
    G(F_BALANCE, 0, 0, 0, 0);
    pointer_off();
    micky_guest(GP(F_FINANCE), U(GP(P_NONAME)), U(VP(P_FRAME)), FrameRow, 0, 1, 0xe);
    pointer_on();
}

/* ---- his panel ----------------------------------------------------------------------------- */

static void panel_show(void) { show(work_picture, PanelX, PanelY, PanelW, PanelH); }

static void panel_open(void)
{
    open_area(PanelX, PanelY, PanelW, PanelH);
    game_work = VP(P_WORK);
    VP_SET(P_WORK, work_picture);     /* the game's face and item picture routines draw into ours */
    put(&pictures[PicPanel], work_picture, WorkRow, 0, 0, 0);
    put_face(work_picture);
    if (!V8(P_OPT_TEXT)) draw_lot();
    grey_buttons();
    panel_show();
}

static void panel_close(void)
{
    close_area();
    VP_SET(P_WORK, game_work);
}

static char spoken[600];

/* for the log: milliseconds since he was first heard of in this run */
static int log_ms(void)
{
    static uint32_t start;
    if (!start) start = host_ticks_ms() - 1;
    return (int)(host_ticks_ms() - start);
}

/* the text of a line with the amount put in for its $KEY$ [loc_BAE18] */
static void line_text(int line, const char *key, int amount)
{
    const char *text = line >= 0 && line < LineCount && cfg.lines[line] ? cfg.lines[line] : "";
    const char *at = key ? strstr(text, key) : NULL;
    if (at) host_snprintf(spoken, sizeof spoken, "%.*s$%d%s", (int)(at - text), text, amount, at + strlen(key));
    else host_strcpy(spoken, sizeof spoken, text);
}

static void talk(int line, int amount, int x, int y)
{
    int recorded = speech_prepare(line, amount);
    fprintf(stderr, "Micky says line %d at %d ms: %s | %s\n", line, log_ms(), recorded ? say_files : "(no sound)", spoken);
    memcpy(VP(P_SHEET), pictures[PicPortrait].pixels, SheetRow * SheetRows);
    /* the game's talks set loc_92F8B before they speak, except the native guides' (loc_297D4),
       which play their recording only while it is still 1 (the game's start value) from the talk
       before: put back what was there, not 0, or the next guide line after Micky is silent */
    unsigned char before = V8(P_REC);
    V8(P_REC) = (unsigned char)recorded;
    V8(P_REC_KIND) = 0;
    V8(P_REC_PHASE) = 0;
    micky_guest(GP(F_TALK), U(x), U(y), U(strlen(spoken) * 80), 0, 3, 0, U(GP(P_EMPTY)), 1);
    G(F_ARCHIVE_CLOSE, 0, 0, 0, 0);
    V8(P_REC) = before;
    fprintf(stderr, "Micky has spoken line %d at %d ms\n", line, log_ms());
}

/* Micky says a line in his panel [loc_BB134]; controls: afterwards the asking price, the amount
 * field, the lot and the live buttons appear. */
static void say(int line, const char *key, int amount, int controls)
{
    line_text(line, key, amount);
    if (V8(P_OPT_TEXT)) {
        put(&pictures[PicBox], work_picture, WorkRow, BoxX, BoxY, 0);
        draw_column(spoken, 0xed, 1, work_picture, WorkRow, 0x4b, 7, 0x82, 0, 2, line_height(2) - 2, 0);
        panel_show();
    }
    G(F_POLL, 0, 0, 0, 0);
    talk(line, key ? amount : 0, PanelX + FaceX - 1, PanelY + FaceY - 1);
    if (controls) {
        int cash = V32(P_CASH);
        draw_text("$", work_picture, WorkRow, 0x13, 0x4b, 0, 0x2a, 1, 2);
        draw_number(offer.asking, 5, work_picture, WorkRow, 0x18, 0x4b, 0x28, 1, 2);
        draw_amount(offer.asking < cash ? offer.asking : cash < 0 ? 0 : cash);
        if (V8(P_OPT_TEXT)) draw_lot();
        for (int b = 0; b < ButtonCount; ++b) draw_button(b, 0);
        panel_show();
    }
}

static int pointer_in(int button)
{
    int x = V32(P_MX) - PanelX, y = V32(P_MY) - PanelY;
    return x >= buttons[button].x && x < buttons[button].x + buttons[button].w &&
           y >= buttons[button].y && y < buttons[button].y + buttons[button].h;
}

/* The bid [loc_BC994]: arrows change the amount by its step between lowest and the cash;
 * OFFER or Enter gives the amount, CANCEL or Escape -1. */
static int bid_entry(int amount, int lowest)
{
    int cash = V32(P_CASH), result = -2;
    if (cash < 0) cash = 0;
    if (amount < 0) amount = 0;
    if (test_bid > 0) {
        --test_bid;
        fprintf(stderr, "Micky: test bid %d\n", amount);
        return amount;
    }
    G(F_RELEASE, 0, 0, 0, 0);
    while (result == -2) {
        G(F_POLL, 0, 0, 0, 0);
        if (G(F_KEY, 0, 0, 0, 0)) {
            KeyTranslateGuest(KeysAmount);
            int key = (int)(G(F_GETKEY, 0, 0, 0, 0) & 0xff);
            if (!key) G(F_GETKEY, 0, 0, 0, 0);
            else if (key == 0x1b) result = -1;
            else if (key == 0x0d) result = amount;
        }
        if (result != -2 || !(V32(P_BUTTONS) & 1)) continue;
        for (int b = 0; b < ButtonCount; ++b) {
            if (!pointer_in(b)) continue;
            G(F_CLICK, 0, 0, 0, 0);
            draw_button(b, 1);
            if (b == ButtonCancel || b == ButtonOffer) {
                panel_show();
                int inside = 1;
                while (V32(P_BUTTONS) & 1) {       /* released on the button = pressed */
                    G(F_POLL, 0, 0, 0, 0);
                    if (V32(P_BUTTONS) & 1) inside = pointer_in(b);
                }
                draw_button(b, 0);
                panel_show();
                if (inside) result = b == ButtonCancel ? -1 : amount;
            } else {
                /* held: again after 500 ms, then faster and faster [loc_374DC] */
                uint32_t next = host_ticks_ms();
                int repeats = -1;
                while ((V32(P_BUTTONS) & 1) && pointer_in(b)) {
                    if ((int)(host_ticks_ms() - next) >= 0) {
                        int step = b == ButtonLeft ? -amount_step(amount - 5) : amount_step(amount);
                        amount += step;
                        if (amount < lowest) amount = lowest;
                        else if (amount > cash) amount = cash;
                        draw_amount(amount);
                        panel_show();
                        if (repeats < 18) ++repeats;
                        next = host_ticks_ms() + (repeats == 0 ? 500 : 200 - repeats * 10);
                    }
                    G(F_POLL, 0, 0, 0, 0);
                }
                draw_button(b, 0);
                panel_show();
            }
            break;
        }
    }
    grey_buttons();
    panel_show();
    return result;
}

static void count_visit(int outcome)
{
    kept.history[kept.met % History] = (unsigned char)outcome;
    ++kept.met;
}

static uint32_t wait_ms(int low, int span, int halve)
{
    int ms = rnd(span) + low;
    if (halve) ms /= 2;
    if (test_wait >= 0) ms = test_wait;
    return host_ticks_ms() + (uint32_t)ms;
}

/* the four opening lines [loc_BCFD8] */
static void opening_lines(void)
{
    int line;
    /* Deadly Games greets with lines 29-33 after a lost mission; a day here is not won or lost. */
    if (kept.met == 0) line = rnd(5);
    else {
        int block = kept.met < 3 ? 1 : kept.met < 8 ? 2 : 3, count[4] = { 0, 0, 0, 0 }, class = 0;
        int looked = kept.met > History ? History : kept.met;
        for (int i = 0; i < looked; ++i) ++count[kept.history[i] & 3];
        if (count[0] != looked)
            for (int i = 1, most = 0; i < 4; ++i)
                if (count[i] >= most) { most = count[i]; class = i; }
        line = (block - 1) * 8 + 5 + class * 2 + rnd(2);
    }
    say(line, NULL, 0, 0);
    int size = offer.line_count <= 2 ? 0 : offer.line_count <= 4 ? 1 : 2;
    int premium = offer.premium > 2 ? 2 : offer.premium;
    say(size * 6 + 0x22 + premium * 2 + rnd(2), NULL, 0, 0);
    say((5 - offer.claimed_class) * 3 + 0x34 + rnd(3), NULL, 0, 0);
    say(0x43 + rnd(5), "$AMOUNT$", offer.asking, 1);
}

/* he turns up: panel, talk, the first bid and his reaction [loc_BD37C, loc_BD20C] */
static void visit_open(void)
{
    int cash = V32(P_CASH);
    fprintf(stderr, "Micky: he is here (day %d, cash %d, asking %d)\n", V32(P_DAY), cash, offer.asking);
    visit.bidding = 1;
    visit.bid = NoBidYet;
    visit.round = 0;
    panel_open();
    opening_lines();
    int bid = bid_entry(offer.asking < cash ? offer.asking : cash, 0);
    if (bid < 0) bid = 0;
    int percent = offer.asking ? bid * 100 / offer.asking : 0;
    visit.bid_class = bid == 0 ? 0 : percent < offer.insult ? 1 : percent < 100 ? 2 : percent == 100 ? 3 : percent <= 125 ? 4 : 5;
    static const int first[6] = { 0x48, 0x4d, 0x50, 0x53, 0x56, 0x59 };
    fprintf(stderr, "Micky: first bid %d = %d %% of the asking price, reaction class %d\n", bid, percent, visit.bid_class);
    say(first[visit.bid_class] + rnd(visit.bid_class == 0 ? 5 : 3), NULL, 0, 0);
    panel_close();
    if (visit.bid_class < 2) {       /* no bid, or an insulting one: that was the visit */
        visit.bidding = 0;
        count_visit(0);
        bid = 0;
    }
    if (bid > 0) {
        V32(P_CASH) -= bid;
        visit.held = bid;
        refresh_money();
        fprintf(stderr, "Micky: bid %d held back, cash %d -> %d\n", bid, cash, V32(P_CASH));
        visit.state = Collecting;
    }
    visit.bid = bid;
}

static int micky_haggling(void);

/* all bids are in: the second customer, then sold / refused / another round [loc_BC044]. Without
 * haggling (settings.json "mickyHaggling" 0) there is no second customer: a bid at his reserve or
 * more buys the lot, below it he refuses. */
static void decide(void)
{
    int top = 0, second = 0, leader = Nobody, leaders = 0, bidders = 0;
    if (visit.bidding) {
        ++bidders;
        if (visit.bid > 0) { top = visit.bid; leader = 0; leaders = 1; }
    }
    if (bidders && micky_haggling()) {
        int beat = visit.round == 0 ? offer.reserve : visit.leading + visit.increment;
        int chance = 100 - beat * 100 / offer.true_value / 2;
        if (chance < 0) chance = 0;
        if (chance > 100) chance = 100;
        int roll = rnd(100);
        if (test_rival > 0) { --test_rival; roll = 0; if (chance < 20) chance = 20; }
        else if (test_rival == 0) roll = 100;
        fprintf(stderr, "Micky: second customer, price to beat %d, chance %d %%, roll %d\n", beat, chance, roll);
        if (roll < chance) {
            int rival = round_amount((chance - roll) * beat / 100 + beat);
            fprintf(stderr, "Micky: the second customer bids %d against %d\n", rival, top);
            if (rival > top) { second = top; top = rival; leader = Rival; leaders = 1; ++bidders; }
            else {
                if (rival > second) second = rival;
                if (rival == top) { ++leaders; ++bidders; }
            }
        }
    }
    if (bidders <= 1) {
        if (top < offer.reserve) visit.winner = Nobody;
        else {
            int percent = top * 100 / offer.true_value - 100;
            visit.winner = leader;
            visit.deal_class = percent <= -25 ? 2 : percent >= 25 ? 0 : 1;
        }
        /* Deadly Games keeps the player waiting 10-20 s for his answer; with fixed prices there is
           nothing to wait for, he answers at once */
        visit.timer = micky_haggling() ? wait_ms(10000, 10000, 0) : host_ticks_ms();
        visit.state = Result;
        fprintf(stderr, "Micky: decided, %s (bid %d, reserve %d); he answers in %d ms\n",
                visit.winner == 0 ? "sold" : "not sold", top, offer.reserve, (int)(visit.timer - host_ticks_ms()));
        return;
    }
    visit.leading = top;
    visit.tied = leaders;
    if (visit.bidding && (leaders > 1 || top > visit.bid)) visit.bid = NoBidYet;
    int increment = (top - second) / 2;
    if (increment < top / 10) increment = top / 10;
    if (increment > top / 4) increment = top / 4;
    if (increment > 25000) increment = 25000;
    visit.increment = round_to(increment, amount_step(top + increment));
    visit.timer = wait_ms(10000, 10000, 1);
    visit.state = NextRound;
    fprintf(stderr, "Micky: another round, leading bid %d (%d leader(s)), new minimum %d; he is back in %d ms\n",
            top, leaders, top + visit.increment, (int)(visit.timer - host_ticks_ms()));
}

/* another round: the leading bid, the new minimum, bid again or drop out [loc_BCAD8] */
static void next_round(void)
{
    V32(P_CASH) += visit.held;
    visit.held = 0;
    refresh_money();
    panel_open();
    ++visit.round;
    int minimum = visit.leading + visit.increment;
    offer.asking = minimum;
    int line = visit.tied > 1 ? 0x64 + rnd(3) : 0x79 + rnd(visit.round == 1 ? 4 : 5);
    say(line, "$AMOUNTBID$", visit.leading, 0);
    say(0x7e + rnd(5), "$AMOUNT$", minimum, 1);
    int cash = V32(P_CASH), start = minimum < cash ? minimum : cash < 0 ? 0 : cash;
    int bid = bid_entry(start, start);
    if (bid < 0) bid = 0;
    if (bid < minimum) {
        fprintf(stderr, "Micky: round %d, the player drops out (bid %d, minimum %d)\n", visit.round + 1, bid, minimum);
        visit.bidding = 0;
        count_visit(0);
        bid = 0;
        line = (visit.round == 1 ? 0x83 : 0x88) + rnd(5);
    } else {
        V32(P_CASH) -= bid;
        visit.held = bid;
        refresh_money();
        fprintf(stderr, "Micky: round %d, bid %d held back (minimum %d), cash %d -> %d\n", visit.round + 1, bid, minimum, cash, V32(P_CASH));
        line = (bid == minimum ? 0x8d : 0x92) + rnd(5);
    }
    say(line, NULL, 0, 0);
    panel_close();
    visit.bid = bid;
}

/* The ordinary talking-head dialog of the game (panel, face, name, text) with Micky in it
 * [loc_39508 -> loc_36214; this game's loc_28C84 does the same for its own speakers]. */
static void dialog_say_amount(int line, const char *key, int amount)
{
    unsigned char *work = VP(P_WORK), *panel = VP(P_PANEL);
    line_text(line, key, amount);
    for (int j = 0; j < DialogH; ++j) memcpy(work + j * WorkRow, panel + j * DialogRow, DialogRow);
    put_face(work);
    if (V8(P_OPT_TEXT)) draw_column(spoken, 0xed, 8, work, WorkRow, 0x4b, 7, 0x82, 0, 2, line_height(2) - 2, 0);
    G(F_RELEASE, 0, 0, 0, 0);
    show(work, DialogX, DialogY, PanelW, DialogH);
    talk(line, key ? amount : 0, DialogX + FaceX - 1, DialogY + FaceY - 1);
}

static void dialog_say(int line) { dialog_say_amount(line, NULL, 0); }

static int lot_fits_pool(void)
{
    unsigned pending[256] = {0};
    for (int n = 0; n < offer.line_count; ++n) {
        int item = offer.line[n].item;
        pending[item] += offer.line[n].quantity;
        if (guest_stock[item] + pending[item] > 99) return 0; /* loc_51D50's limit per item */
    }
    return 1;
}

/* his answer [loc_BC440] */
static void announce(void)
{
    int cash = V32(P_CASH);
    int pool_full = visit.winner == 0 && !lot_fits_pool();
    if (visit.bid_class >= 2 && !pool_full) {
        if (visit.winner == 0) {
            open_area(DialogX, DialogY, PanelW, DialogH);
            dialog_say((visit.bid_class == 2 ? 0x5c : visit.bid_class == 3 ? 0x5e : 0x60) + rnd(2));
            count_visit(visit.deal_class == 0 ? 3 : visit.deal_class == 1 ? 2 : 1);
            int more = rnd(15);
            if (more <= 10) dialog_say(more <= 5 ? 0x67 + more : 0x98 + more - 6);
            close_area();
        } else if (visit.winner == Nobody && visit.bidding) {
            open_area(DialogX, DialogY, PanelW, DialogH);
            dialog_say(visit.round == 0 ? 0xa8 + rnd(5) : 0x62 + rnd(2));
            close_area();
        }
    }
    if (visit.winner == 0 && !pool_full) {
        for (int n = 0; n < offer.line_count; ++n) {
            int item = offer.line[n].item, before = guest_stock[item];
            for (int unit = 0; unit < offer.line[n].quantity; ++unit) {
                static unsigned char record[16];
                memset(record, 0, sizeof record);
                record[0] = (unsigned char)item;
                record[2] = offer.line[n].condition;
                G(F_RECORD, record, 0, 2, 0);
                G(F_STOCK_ADD, record, 0, 0, 0);
            }
            fprintf(stderr, "Micky: delivered item %d (%.15s) x %d, condition %d; base stock %d -> %d\n", item,
                    guest_item_names + item * 15, offer.line[n].quantity, offer.line[n].condition, before, guest_stock[item]);
        }
        fprintf(stderr, "Micky: sold for %d (true value %d, deal class %d); cash stays %d\n", visit.held, offer.true_value, visit.deal_class, cash);
        for (int n = 0; n < offer.line_count; ++n) {      /* what he sold is gone from his own stock */
            int item = offer.line[n].item, left = kept.stock[item] - offer.line[n].quantity;
            kept.stock[item] = (unsigned char)(left < 0 ? 0 : left);
        }
        G(F_MESSAGE, HostText("STR_JAP_SHOP_THE_ITEMS_YOU_VE_PURCHASED_HAVE_BEEN_ADDED_TO_YOUR_INVENTORY_POOL", "The items you've purchased have been added to your inventory pool"), 0, 0, 0);
        /* Deadly Games lets a merc comment on a bargain or a bad deal here; this game has no such line. */
    } else {
        V32(P_CASH) += visit.held;
        if (pool_full)
            G(F_MESSAGE, HostText("STR_JAP_SHOP_THE_INVENTORY_POOL_CAN_T_HOLD_THE_ENTIRE_LOT_YOUR_BID_HAS_BEEN_REFUNDED", "The inventory pool can't hold the entire lot. Your bid has been refunded."), 0, 0, 0);
        fprintf(stderr, "Micky: no sale, %d returned, cash %d -> %d\n", visit.held, cash, V32(P_CASH));
    }
    visit.held = 0;
    refresh_money();
    visit.state = Idle;
}

/* ---- selling to him [loc_BFCA8 and helpers] -------------------------------------------------- */

/* More of the game for the selling part (enum below; once the list guest_micky2_ptrs of patch-micky2.ps1). */
GUEST_LABEL(loc_222B50);
GUEST_LABEL(loc_229C38);
GUEST_LABEL(loc_67478);
GUEST_LABEL(loc_90B7C);
GUEST_LABEL(loc_93E60);
GUEST_LABEL(loc_9345A);
static void *const guest_micky2_ptrs[] = {
    gl_loc_222B50,     /* 0 the item record on the pointer (12 bytes: item, units, condition, attached item, ...) */
    gl_loc_229C38,     /* 1 the merc whose equipment the team screen shows (0x63 = the overview) */
    gl_loc_67478,      /* 2 pointer picture for an item (eax item, 0 = the plain pointer) */
    gl_loc_90B7C,      /* 3 picture name of the team screen's lower panel */
    gl_loc_93E60,      /* 4 variable: the screen's background picture (320 a row) */
    gl_loc_9345A + 2,  /* 5 first native button's Y coordinate, with 10 bytes between entries */
};
enum { Q_HAND, Q_TEAM_MERC, F2_POINTER, Q_TEAM_PANEL, Q_BACKGROUND, Q_BUTTON_Y };
#define HAND ((unsigned char *)guest_micky2_ptrs[Q_HAND])
#define V32P2(i) (*(int *)guest_micky2_ptrs[i])
enum { StockX = 79, StockW = 20, StockTop = 72, StockEnd = 124, StockShift = 15,
       StockUpButton = 12, StockPercentButton = 14, ButtonStride = 10,
       SellX = StockX, SellY = 116, SellW = 20, SellH = 15,
       NoMerc = 0x63 };
static int compact_preparation;

/* The native coordinates drive both mouse hit testing and pressed artwork. Restore them
 * when the preparation screen returns so other screens retain the original table. */
void HostMickyPreparationLayout(int entering)
{
    int compact = entering && cfg.usable && cfg.setting && cfg.enabled && selling_art;
    if (compact == compact_preparation) return;
    unsigned char *button_y = guest_micky2_ptrs[Q_BUTTON_Y];
    for (int i = StockUpButton; i <= StockPercentButton; ++i)
        *(short *)(button_y + i * ButtonStride) += compact ? -StockShift : StockShift;
    compact_preparation = compact;
}

void HostMickyPreparationBackground(unsigned char *background)
{
    if (!compact_preparation) return;
    /* INVMAP.PCC contains the resting controls. Move the entire strip and fill the vacated
     * rows with the texture immediately below it, reflected at the join. */
    for (int y = StockTop; y < StockEnd; ++y)
        memcpy(background + (y - StockShift) * FrameRow + StockX,
               background + y * FrameRow + StockX, StockW);
    for (int row = 0; row < StockShift; ++row)
        memcpy(background + (StockEnd - 1 - row) * FrameRow + StockX,
               background + (StockEnd + row) * FrameRow + StockX, StockW);
    put(&pictures[PicSell], background, FrameRow, SellX, SellY, 0);
}

/* Every morning: his patience comes back [loc_C0654], other customers buy from his stock
 * [loc_BB474, start] and what he would pay for each item is rolled anew [loc_BF4D0]. */
static void new_day_selling(int day)
{
    if (kept.patience < 25) {
        int more = (25 - kept.patience) / 5, add = more + 1;
        if (more > 0) add += rnd(more);
        kept.patience = (unsigned char)(kept.patience + add);
    }
    int items = 1;
    for (int item = 1; item < 255; ++item)
        if (cfg.price[item] > 0) items = item + 1;
    for (int n = 0; n < 5; ++n) {
        int item = rnd(items);
        if (!kept.stock[item]) continue;
        int gone = rnd(kept.stock[item]) + 1;
        fprintf(stderr, "Micky: other customers bought %d of his %d of item %d\n", gone, kept.stock[item], item);
        kept.stock[item] = (unsigned char)(kept.stock[item] - gone);
    }
    for (int item = 1; item < 255; ++item) {
        if (cfg.price[item] <= 0) continue;
        if (rnd(100) >= 100 - cfg.no_demand) kept.demand[item] = 0;
        else if (day <= 1) kept.demand[item] = (unsigned char)(rnd(51) + 75);
        else if (!kept.demand[item]) kept.demand[item] = (unsigned char)(rnd(51) + 50);
        else {
            int demand = kept.demand[item] + rnd(51) - 25;
            kept.demand[item] = (unsigned char)(demand < 50 ? 50 : demand > 200 ? 200 : demand);
        }
    }
}

/* What the item on the pointer is worth to him [loc_BFA38]: per unit the price, less the more
 * he already holds, times condition, times today's demand. */
static int sell_valuation(int units, int jammed)
{
    const unsigned char *hand = HAND;
    int item = hand[0], price = cfg.price[item], demand = kept.demand[item], sum = 0;
    if (price <= 0 || !demand) return 0;
    for (int i = 0; i < units; ++i) {
        int condition = !guest_items[item * 12 + 8] ? 100 : i == 0 ? hand[2] : hand[7 + i];
        int percent = 75 - (kept.stock[item] + i) * 10 / price_class(price);
        if (percent < 10) percent = 10;
        sum += ((percent * price * condition / 10000) & 0xffff) * demand / 100;
    }
    if (jammed) sum -= sum * 10 / 100;
    return round_amount(sum);
}

static void put_part(const Picture *p, int sx, int sy, int w, int h, unsigned char *to, int row, int x, int y, int skip_zero)
{
    for (int j = 0; j < h; ++j)
        for (int i = 0; i < w; ++i) {
            unsigned char c = p->pixels[(sy + j) * p->width + sx + i];
            if (c || !skip_zero) to[(y + j) * row + x + i] = c;
        }
}

enum { HagCancel, HagOffer, HagLeft, HagRight, HagCount };
static const struct { int x, y, w, h; } hag[HagCount] = { { 90, 55, 50, 15 }, { 156, 55, 50, 15 }, { 100, 34, 20, 16 }, { 167, 34, 20, 16 } };

static void hag_button(unsigned char *work, int button, int down, int accept)
{
    int x = hag[button].x, y = hag[button].y;
    if (button == HagCancel) put_part(&pictures[PicHaggle], 50, down ? 15 : 0, 50, 15, work, WorkRow, x, y, 1);
    else if (button == HagOffer && accept) put(&pictures[down ? PicAcceptDown : PicAccept], work, WorkRow, x, y, 1);
    else if (button == HagOffer) put_part(&pictures[PicHaggle], 0, down ? 15 : 0, 50, 15, work, WorkRow, x, y, 1);
    else {
        put_part(&pictures[PicBrush], down ? 0 : 20, 0, 20, 16, work, WorkRow, x, y, 1);
        put(&pictures[button == HagLeft ? PicLeft : PicRight], work, WorkRow, x + 4, y + 3, 1);
    }
}

static void hag_amount(unsigned char *work, int amount)
{
    put(&pictures[PicField], work, WorkRow, 0x7a, 0x22, 1);
    put(&pictures[PicFieldEnd], work, WorkRow, 0x7a + 15, 0x22, 1);
    draw_text("$", work, WorkRow, 0x7a + 2, 0x22 + 2, 0, 0x28, 1, 2);
    draw_number(amount, 5, work, WorkRow, 0x7a + 9, 0x22 + 2, 0x28, 1, 2);
}

static int hag_in(int button)
{
    int x = V32(P_MX) - DialogX, y = V32(P_MY) - DialogY;
    return x >= hag[button].x && x < hag[button].x + hag[button].w && y >= hag[button].y && y < hag[button].y + hag[button].h;
}

/* The question "Sell ... to Micky for $n ?" with the amount field [loc_BF6B4, loc_BF5EC]. The
 * amount moves between his offer and highest; at his offer the right button reads ACCEPT, above
 * it OFFER. Returns the amount, or -1 for CANCEL. */
static int haggle_dialog(const char *question, int amount, int his_offer, int highest)
{
    unsigned char *work = VP(P_WORK), *panel = VP(P_PANEL);
    int result = -2;
    for (int j = 0; j < DialogH; ++j) memcpy(work + j * WorkRow, panel + j * DialogRow, DialogRow);
    put_face(work);
    draw_column(question, 0x28, 1, work, WorkRow, 0x8c, 0xa, 0x86, 1, 2, line_height(2), 0);
    int buttons = his_offer == highest ? HagLeft : HagCount;   /* a fixed price: no arrows */
    for (int b = 0; b < buttons; ++b) hag_button(work, b, 0, amount == his_offer);
    hag_amount(work, amount);
    G(F_RELEASE, 0, 0, 0, 0);
    show(work, DialogX, DialogY, PanelW, DialogH);
    while (result == -2) {
        G(F_POLL, 0, 0, 0, 0);
        if (G(F_KEY, 0, 0, 0, 0)) {   /* Escape = CANCEL, Enter = ACCEPT / OFFER, as in the bid panel */
            KeyTranslateGuest(KeysAmount);
            int key = (int)(G(F_GETKEY, 0, 0, 0, 0) & 0xff);
            if (!key) G(F_GETKEY, 0, 0, 0, 0);
            else if (key == 0x1b) result = -1;
            else if (key == 0x0d) result = amount;
        }
        if (result != -2 || !(V32(P_BUTTONS) & 1)) continue;
        for (int b = 0; b < buttons; ++b) {
            if (!hag_in(b)) continue;
            G(F_CLICK, 0, 0, 0, 0);
            hag_button(work, b, 1, amount == his_offer);
            show(work, DialogX, DialogY, PanelW, DialogH);
            if (b == HagCancel || b == HagOffer) {
                int inside = 1;
                while (V32(P_BUTTONS) & 1) {
                    G(F_POLL, 0, 0, 0, 0);
                    if (V32(P_BUTTONS) & 1) inside = hag_in(b);
                }
                if (inside) result = b == HagCancel ? -1 : amount;
            } else {
                uint32_t next = host_ticks_ms();
                int repeats = -1;
                while ((V32(P_BUTTONS) & 1) && hag_in(b)) {
                    if ((int)(host_ticks_ms() - next) >= 0) {
                        amount += b == HagLeft ? -amount_step(amount - 5) : amount_step(amount);
                        if (amount < his_offer) amount = his_offer;
                        else if (amount > highest) amount = highest;
                        hag_amount(work, amount);
                        hag_button(work, HagOffer, 0, amount == his_offer);
                        show(work, DialogX, DialogY, PanelW, DialogH);
                        if (repeats < 18) ++repeats;
                        next = host_ticks_ms() + (repeats == 0 ? 500 : 200 - repeats * 10);
                    }
                    G(F_POLL, 0, 0, 0, 0);
                }
            }
            hag_button(work, b, 0, amount == his_offer);
            show(work, DialogX, DialogY, PanelW, DialogH);
            break;
        }
    }
    return result;
}

/* He turns the item down with a line; offered the same thing again he says so first and likes
 * it less [loc_BF9A4]. */
static void sell_refuse(int line)
{
    if (selling.offered && memcmp(selling.last, HAND, 12) == 0) {
        dialog_say(0x97);
        if (kept.patience) --kept.patience;
    }
    dialog_say(line);
    memcpy(selling.last, HAND, 12);
    selling.offered = 1;
}

static void sell_walk(void)
{
    selling.walked = 0xc3 + rnd(5);
    dialog_say(selling.walked);
    fprintf(stderr, "Micky: he has had enough of the haggling for today\n");
}

/* the deal [loc_BFB8C]: his stock grows, the item leaves the pointer, the money arrives */
static void sell_done(int item, int units, int price)
{
    int cash = V32(P_CASH), held = kept.stock[item] + units;
    kept.stock[item] = (unsigned char)(held > 255 ? 255 : held);
    memset(HAND, 0, 12);
    micky_guest(guest_micky2_ptrs[F2_POINTER], 0, 0, 0, 0, 0);
    V32(P_CASH) += price;
    G(F_BALANCE, 0, 0, 0, 0);
    /* The cost fields of the team screen, the way the screen itself redraws them (loc_48F47):
     * the lower panel anew into the background picture with the four numbers. Only the part
     * with the numbers goes onto the frame; the left part shows the merc's values. */
    unsigned char *back = (unsigned char *)guest_ptr(*(uint32_t *)guest_micky2_ptrs[Q_BACKGROUND]), *frame = VP(P_FRAME);
    static unsigned char left[54 * 140];
    for (int j = 0; j < 54; ++j) memcpy(left + j * 140, back + (146 + j) * FrameRow, 140);
    micky_guest(GP(F_FINANCE), U(guest_micky2_ptrs[Q_TEAM_PANEL]), U(back), FrameRow, 0x1b, 1, 0x1e);
    pointer_off();
    for (int j = 0; j < 54; ++j) {
        memcpy(back + (146 + j) * FrameRow, left + j * 140, 140);
        memcpy(frame + (146 + j) * FrameRow + 140, back + (146 + j) * FrameRow + 140, FrameRow - 140);
    }
    pointer_on();
    fprintf(stderr, "Micky: bought item %d (%.15s) x %d for %d; cash %d -> %d; he now holds %d of it\n", item,
            guest_item_names + item * 15, units, price, cash, V32(P_CASH), kept.stock[item]);
    if (rnd(4) == 0) dialog_say(0x9d + rnd(5));
    int patience = kept.patience + 5 - price_class(price);
    kept.patience = (unsigned char)(patience > 255 ? 255 : patience);
}

/* settings.json "mickyHaggling": 1 = Deadly Games' trading: a second customer can outbid the player's
 * bid for a lot, and the price of an item sold to him is haggled over; 0 (default) = fixed prices:
 * a bid at his price buys the lot at once, and he names one price for an item sold to him (read at
 * each decision, so the settings screen changes it at once) */
const char *HostSettingText(const char *key); /* host-mods-options.c */
static int micky_haggling(void)
{
    const char *text = HostSettingText("mickyHaggling");
    return text && (*text == '1' || *text == 't');
}

/* The item on the pointer is offered to Micky [loc_BFCA8]. */
static void sell_item(void)
{
    unsigned char *hand = HAND;
    int item = hand[0];
    if (!item || item >= 255 || !cfg.usable || !cfg.setting || !cfg.enabled || !selling_art) return;
    if (visit.state != Idle) {
        G(F_MESSAGE, HostText("STR_JAP_MICKY_MICKY_IS_QUITE_BUSY_AT_THIS_TIME_TRY_AGAIN_LATER", "Micky is quite busy at this time...  Try again later."), 0, 0, 0);
        return;
    }
    if (kept.met == 0 || !selling.buys || visit.pending) {
        G(F_MESSAGE, HostText("STR_JAP_MICKY_MICKY_IS_UNAVAILABLE_TRY_AGAIN_ANOTHER_DAY", "Micky is unavailable.  Try again another day."), 0, 0, 0);
        return;
    }
    int single = guest_items[item * 12 + 4] <= 1, units = single ? 1 : hand[1], jammed = single && (hand[1] & 0x80);
    fprintf(stderr, "Micky: offered item %d (%.15s) x %d, condition %d; price %d, demand %d %%, he holds %d, patience %d\n", item,
            guest_item_names + item * 15, units, hand[2], cfg.price[item], kept.demand[item], kept.stock[item], kept.patience);
    open_area(DialogX, DialogY, PanelW, DialogH);
    if (!kept.patience) {
        if (selling.walked) dialog_say(0x97);
        else selling.walked = 0xc3 + rnd(5);
        dialog_say(selling.walked);
    } else if (guest_items[item * 12 + 8] && hand[2] < 10) sell_refuse(0xc1);        /* broken */
    else if (single && hand[3]) sell_refuse(0x75 + rnd(2));                         /* something is attached */
    else if (cfg.price[item] <= 0) sell_refuse(0x73 + rnd(2));                      /* nothing he deals in */
    else if (!kept.demand[item]) sell_refuse(0xad + rnd(5));                        /* no use for it today */
    else {
        int value = sell_valuation(units, jammed);
        int his = round_amount(value * cfg.sell_offer / 100);
        int limit = round_to(value * (cfg.sell_limit_min + rnd(cfg.sell_limit_max - cfg.sell_limit_min + 1)) / 100, amount_step(value));
        int asked = 50000, excess = 99999, warned = 0, final = 0;
        static char question[120], name[16];
        memcpy(name, guest_item_names + item * 15, 15);
        name[15] = 0;
        for (int i = 14; i >= 0 && (name[i] == ' ' || !name[i]); --i) name[i] = 0;
        fprintf(stderr, "Micky: his valuation %d, opening offer %d, he goes up to %d\n", value, his, limit);
        if (!micky_haggling()) {
            /* without haggling (settings.json "mickyHaggling" 0, the default): one fair price, the
             * middle of what he would go up to; ACCEPT or CANCEL, his patience is not touched */
            his = round_to(value * (cfg.sell_limit_min + cfg.sell_limit_max) / 200, amount_step(value));
            dialog_say_amount(jammed ? 0xcd : 0x6d + rnd(6), "$BUYAMOUNT$", his);
            if (units == 1) host_snprintf(question, sizeof question, HostTextFormat("STR_JAP_SHOP_SELL_S_TO_MICKY_FOR_D", "Sell %s to Micky for $%d ?"), name, his);
            else host_snprintf(question, sizeof question, HostTextFormat("STR_JAP_SHOP_SELL_D_SS_TO_MICKY_FOR_D", "Sell %d %ss to Micky for $%d ?"), units, name, his);
            int answer = haggle_dialog(question, his, his, his);
            fprintf(stderr, "Micky: fixed price %d, the player answers %d\n", his, answer);
            if (answer >= 0) sell_done(item, units, his);
            else if (rnd(2)) dialog_say(0xa5 + rnd(3));
            close_area();
            G(F_RELEASE, 0, 0, 0, 0);
            return;
        }
        dialog_say_amount(jammed ? 0xcd : 0x6d + rnd(6), "$BUYAMOUNT$", his);
        for (;;) {
            if (units == 1) host_snprintf(question, sizeof question, HostTextFormat("STR_JAP_SHOP_SELL_S_TO_MICKY_FOR_D", "Sell %s to Micky for $%d ?"), name, his);
            else host_snprintf(question, sizeof question, HostTextFormat("STR_JAP_SHOP_SELL_D_SS_TO_MICKY_FOR_D", "Sell %d %ss to Micky for $%d ?"), units, name, his);
            int before = asked, answer = haggle_dialog(question, asked == 50000 ? his : asked, his, asked);
            fprintf(stderr, "Micky: he offers %d, the player answers %d (patience %d)\n", his, answer, kept.patience);
            if (answer < 0) {                                  /* CANCEL */
                if (kept.patience) --kept.patience;
                if (!kept.patience) sell_walk();
                else if (rnd(2)) dialog_say(0xa5 + rnd(3));
                break;
            }
            if (answer <= his) { sell_done(item, units, answer); break; }       /* ACCEPT */
            int percent = limit > 0 ? answer * 100 / limit : 999, old = excess, lowered;
            excess = percent - 100;
            lowered = old - excess;
            asked = answer;
            if (lowered < 3) {                                 /* the player hardly moves */
                if (kept.patience) --kept.patience;
                if (kept.patience && answer == before) --kept.patience;
                if (!kept.patience || warned) { sell_walk(); break; }
                dialog_say(0xce + rnd(5));
                warned = 1;
                excess = old;
                continue;
            }
            warned = 0;
            if (excess <= 0) {                                 /* within what he would pay */
                int chance = amount_step(his) + his >= answer ? 100 : (100 - percent) * 10 / ((answer - his) / amount_step(his));
                int roll = rnd(100);
                if (roll < chance) {
                    dialog_say(0xbc + rnd(5));
                    sell_done(item, units, answer);
                    break;
                }
                if (rnd(100) < roll - chance) { dialog_say(0xb2 + rnd(5)); continue; }
                if (his != limit) {
                    int was = his, more;
                    if (old <= 0) more = his * lowered / 100;
                    else { more = (limit - his) / 3; more += more * (rnd(21) - 10) / 100; }
                    his = round_to(his + more, amount_step(his + more));
                    if (his > limit) his = limit;
                    if (his <= was) his = was + amount_step(was);
                    if (his >= answer) his = answer - amount_step(answer);
                    dialog_say_amount(0xb7 + rnd(5), "$BUYAMOUNT$", his);
                    continue;
                }
            } else {                                           /* more than he would ever pay */
                if (kept.patience) --kept.patience;
                if (kept.patience && excess > 100) --kept.patience;
                if (!kept.patience) { sell_walk(); break; }
                if (rnd(100) < excess) { dialog_say(0xb2 + rnd(5)); continue; }
                if (his != limit) {
                    his += (rnd(5) + 1) * amount_step(his);
                    if (his > limit) his = limit;
                    dialog_say_amount(0xb7 + rnd(5), "$BUYAMOUNT$", his);
                    continue;
                }
            }
            /* he is at his limit: once "the best I can do", then he ends it */
            if (final) { dialog_say(0xc3 + rnd(5)); break; }
            dialog_say_amount(0xc8 + rnd(5), "$BUYAMOUNT$", his);
            final = 1;
        }
    }
    close_area();
    G(F_RELEASE, 0, 0, 0, 0);
}

/* Every pass of the team screen's loop; merc = whose equipment is shown, 0x63 on the overview. */
void HostMickyTeam(int merc)
{
    if (!compact_preparation || (merc & 0xff) == NoMerc) return;
    int x = V32(P_MX), y = V32(P_MY);
    if (!(V32(P_BUTTONS) & 1) || x < SellX || x >= SellX + SellW || y < SellY || y >= SellY + SellH) return;
    unsigned char *frame = VP(P_FRAME);
    int inside = 1;
    G(F_CLICK, 0, 0, 0, 0);
    pointer_off();
    put(&pictures[PicSellDown], frame, FrameRow, SellX, SellY, 0);
    pointer_on();
    while (V32(P_BUTTONS) & 1) {
        G(F_POLL, 0, 0, 0, 0);
        x = V32(P_MX); y = V32(P_MY);
        if (V32(P_BUTTONS) & 1) inside = x >= SellX && x < SellX + SellW && y >= SellY && y < SellY + SellH;
    }
    pointer_off();
    put(&pictures[PicSell], frame, FrameRow, SellX, SellY, 0);
    pointer_on();
    if (inside) sell_item();
}

/* S on the team screen. */
void HostMickySellKey(void)
{
    if (compact_preparation && (V32P2(Q_TEAM_MERC) & 0xff) != NoMerc) sell_item();
}

/* ---- called by the game (patch-micky.ps1) --------------------------------------------------- */

/* The map screen has opened for a new day. */
void HostMickyDay(int day)
{
    load_data();
    reset_visit();
    if (day <= 1) {
        memset(&kept, 0, sizeof kept);
        HostSneakLoad(NULL, 0);
    }
    if (!cfg.usable) return;
    if (!cfg.setting || !cfg.enabled) {
        fprintf(stderr, "Micky: day %d, switched off (setting \"micky\" %d, micky.json enabled %d)\n", day, cfg.setting, cfg.enabled);
        return;
    }
    new_day_selling(day);
    int roll = rnd(100), comes = day >= cfg.first_day && roll < cfg.chance;
    if (test_force) comes = 1;
    if (comes && !make_offer(day)) comes = 0;
    if (!comes) {
        fprintf(stderr, "Micky: day %d, he does not come (roll %d, chance %d %%, from day %d)\n", day, roll, cfg.chance, cfg.first_day);
        return;
    }
    selling.buys = selling_art && (test_force || rnd(100) < cfg.buys_chance);
    int delay = (cfg.delay_min + rnd(cfg.delay_max - cfg.delay_min + 1)) * 1000;
    visit.pending = 1;
    visit.open_at = host_ticks_ms() + (uint32_t)delay;
    fprintf(stderr, "Micky: day %d, he comes (roll %d, chance %d %%%s) in %d ms; met %d times before\n", day, roll, cfg.chance,
            test_force ? ", forced by JA_MICKY_FORCE" : "", delay, kept.met);
    fprintf(stderr, "Micky: today he %s (patience %d)\n", selling.buys ? "also buys" : "does not buy", kept.patience);
}

/* Every pass of the map screen's loop [loc_BCE70]. */
void HostMickyTick(void)
{
    if (visit.pending) {
        if ((int)(host_ticks_ms() - visit.open_at) < 0) return;
        visit.pending = 0;
        visit_open();
        return;
    }
    if (visit.state == Idle) return;
    if (visit.state == Collecting && !(visit.bidding && visit.bid == NoBidYet)) decide();
    if (visit.state == NextRound && (int)(host_ticks_ms() - visit.timer) >= 0) {
        if (visit.bidding && visit.bid == NoBidYet) next_round();
        visit.state = Collecting;
    } else if (visit.state == Result && (int)(host_ticks_ms() - visit.timer) >= 0) {
        announce();
        visit.bid = NoBidYet;
    }
}

/* The day is about to start. 1 = not yet. */
int HostMickyLeave(void)
{
    if (visit.pending) {             /* he was on his way: he catches the player at the door */
        visit.pending = 0;
        visit_open();
        return 1;
    }
    if (visit.state != Idle && visit.bidding) {
        G(F_MESSAGE, HostText("STR_JAP_SHOP_CAN_T_START_THE_DAY_UNTIL_YOU_VE_HEARD_BACK_FROM_MICKY", "Can't start the day until you've heard back from Micky!"), 0, 0, 0);
        return 1;
    }
    visit.state = Idle;
    return 0;
}

/* ---- saves --------------------------------------------------------------------------------- */

/* for the log: what Micky holds himself, as item:count */
static const char *his_stock_text(void)
{
    static char text[900];
    size_t used = 0;
    text[0] = 0;
    for (int item = 1; item < 255 && used + 12 < sizeof text; ++item)
        if (kept.stock[item]) used += (size_t)sprintf(text + used, " %d:%d", item, kept.stock[item]);
    return text[0] ? text : " nothing";
}

/* for the log: what the base stock holds, as item:count */
static const char *stock_text(void)
{
    static char text[900];
    size_t used = 0;
    text[0] = 0;
    for (int item = 1; item < 255 && used + 12 < sizeof text; ++item)
        if (guest_stock[item]) used += (size_t)sprintf(text + used, " %d:%d", item, guest_stock[item]);
    return text[0] ? text : " empty";
}

/* The merchant owns his state and JA's added-stock linked list. The campaign codec
 * owns the container and the feature records following this prefix. */
unsigned HostMickyEncode(unsigned char *payload)
{
    unsigned char *p = payload + CampaignHistoryBytes + 2;
    unsigned count = 0;
    payload[0] = kept.met;
    memcpy(payload + 1, kept.history, History);
    for (unsigned char *node = VP(P_STOCK); node && count < CampaignMaxStockNodes;
         node = guest_ptr(G32(guest_addr(node) + 3))) {
        if (node[0] >= 136) { memcpy(p, node, 3); p += 3; ++count; }
    }
    payload[CampaignHistoryBytes] = (unsigned char)count;
    payload[CampaignHistoryBytes + 1] = (unsigned char)(count >> 8);
    memcpy(p, "SEL", 3);
    p[3] = kept.patience;
    memcpy(p + 4, kept.stock, sizeof kept.stock);
    memcpy(p + 260, kept.demand, sizeof kept.demand);
    fprintf(stderr, "Micky: saved (met %d times, %u stock entries of added items, cash %d); base stock:%s; he holds:%s\n", kept.met, count, V32(P_CASH), stock_text(), his_stock_text());
    return count;
}

void HostMickyResetSave(void)
{
    reset_visit();
    memset(&kept, 0, sizeof kept);
}

void HostMickyDecode(HookRegs *r, const unsigned char *payload, unsigned count, const unsigned char *selling)
{
    if (!payload) {
        fprintf(stderr, "Micky: this save has no Micky block (never met; cash %d); base stock:%s\n", V32(P_CASH), stock_text());
        return;
    }
    kept.met = payload[0];
    memcpy(kept.history, payload + 1, History);
    if (selling) {
        kept.patience = selling[3];
        memcpy(kept.stock, selling + 4, sizeof kept.stock);
        memcpy(kept.demand, selling + 260, sizeof kept.demand);
    }
    HookRegs outer = micky_regs;
    micky_regs = *r;
    for (unsigned i = 0; i < count; ++i) {
        static unsigned char record[16];
        const unsigned char *node = payload + CampaignHistoryBytes + 2 + i * 3;
        if (node[0] < 136 || node[0] == 255) continue;
        memset(record, 0, sizeof record);
        record[0] = node[0];
        record[1] = (unsigned char)(guest_items[node[0] * 12 + 4] > 1 ? 1 : node[1]);
        record[2] = node[2];
        G(F_STOCK_ADD, record, 0, 0, 0);
    }
    micky_regs = outer;
    fprintf(stderr, "Micky: loaded (met %d times, %u stock entries of added items, cash %d); base stock:%s; %s:%s\n", kept.met, count, V32(P_CASH), stock_text(),
            selling ? "he holds" : "block without his stock (older version), he holds", his_stock_text());
}

/* ---- the hooks (patch-micky.ps1, patch-micky2.ps1) -------------------------------------------
 *
 * Each site in the listing is one HOST_HOOK line; the hook calls the function above with what
 * the former assembly passed (it ran them through micky_host on guest_micky_stack; the hook stack
 * takes its place). micky_regs holds the hook's registers for micky_guest while it runs. */

#define MICKY_ENTER(r) HookRegs micky_outer = micky_regs; micky_regs = *(r)
#define MICKY_LEAVE() micky_regs = micky_outer

/* loc_43343: the map screen is ready (before its loop). */
void HookMickyDay(HookRegs *r)
{
    HOOK_COUNT();
    MICKY_ENTER(r);
    HostMickyDay((int)G32(GL(loc_229FA4)));
    MICKY_LEAVE();
}

/* loc_43352: every pass of the map loop. */
void HookMickyTick(HookRegs *r)
{
    HOOK_COUNT();
    MICKY_ENTER(r);
    HostMickyTick();
    MICKY_LEAVE();
}

/* loc_43C32: the day is about to start. ZF = 0: Micky keeps the player (the flag at [esp+0x18] is
 * cleared, jnz loc_43E07); ZF = 1 the day starts. */
void HookMickyLeave(HookRegs *r)
{
    HOOK_COUNT();
    MICKY_ENTER(r);
    int stay = HostMickyLeave();
    MICKY_LEAVE();
    if (stay) G8(HOOK_ESP(r) + 0x18) = 0;
    hook_set_flag(r, HOOK_ZF, !stay);
}

/* loc_489AC: every pass of the team screen's loop. */
void HookMickyTeam(HookRegs *r)
{
    HOOK_COUNT();
    MICKY_ENTER(r);
    HostMickyTeam((int)G32(GL(loc_229C38)));
    MICKY_LEAVE();
}

/* loc_48A41: S on the team screen. */
void HookMickySellKey(HookRegs *r)
{
    HOOK_COUNT();
    MICKY_ENTER(r);
    HostMickySellKey();
    MICKY_LEAVE();
}

/* The map's call of loc_4891C (mission preparation): before and after it. */
void HookMickyPrepEnter(HookRegs *r)
{
    HOOK_COUNT();
    (void)r;
    HostMickyPreparationLayout(1);
}

void HookMickyPrepLeave(HookRegs *r)
{
    HOOK_COUNT();
    (void)r;
    HostMickyPreparationLayout(0);
}

/* loc_47CF4: the equipment background is decoded into [loc_93E60]. */
void HookMickyPrepBackground(HookRegs *r)
{
    HOOK_COUNT();
    (void)r;
    HostMickyPreparationBackground((unsigned char *)guest_ptr(G32(GL(loc_93E60))));
}
