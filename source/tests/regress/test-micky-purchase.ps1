# Compile the production settlement routines with a recording inventory and dialog backend, and the
# sell question (haggle_dialog) with scripted keys.
# Requires clang on PATH or -Compiler pointing to clang.
param([string]$Compiler = 'clang')
$ErrorActionPreference = 'Stop'
$merchant = Get-Content -Raw -LiteralPath (Join-Path $PSScriptRoot '../../host/host-mods-micky.c')
function Get-Function([string]$name) {
    $match = [regex]::Match($merchant, "(?ms)^static (?:int|void) ${name}\([^)]*\)\r?\n\{.*?^\}")
    if (!$match.Success) { throw "Cannot find production function $name" }
    return $match.Value
}
$work = New-Item -ItemType Directory -Path (Join-Path ([IO.Path]::GetTempPath()) ('ja-micky-' + [guid]::NewGuid().ToString('N')))
$src = Join-Path $work.FullName 'test.c'
$exe = Join-Path $work.FullName 'test.exe'
$header = @'
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
enum { Idle = -1, Nobody = -1, Rival = 4, Result = 2, DialogX, DialogY, DialogH, PanelW };
static unsigned char guest_stock[256];
static char guest_item_names[256 * 15];
static struct { unsigned char stock[256]; } kept;
static struct { int line_count, true_value; struct { unsigned char item, condition, quantity; } line[6]; } offer;
static struct { int state, held, bid_class, winner, bidding, deal_class, round; } visit;
static int balance, deliveries, dialogs, wins, redraws;
static const char *message;
#define V32(which) balance
#define G(op, a, b, c, d) op(a)
static void F_RECORD(unsigned char *record) { record[1] = 1; }
static void F_STOCK_ADD(unsigned char *record) {
    assert(record[1] == 1 && record[2] == 81 && guest_stock[record[0]] < 99);
    ++guest_stock[record[0]]; ++deliveries;
}
static void F_MESSAGE(const char *text) { assert(!message); message = text; }
#define HostText(key, english) english
static int rnd(int limit) { return limit - 1; }
static void open_area(int x, int y, int w, int h) {}
static void close_area(void) {}
static void dialog_say(int line) { ++dialogs; }
static void count_visit(int outcome) { ++wins; }
static void refresh_money(void) { ++redraws; }
/* the sell question */
enum { DialogRow = 1, WorkRow = 1, HagLeft = 2, HagCount = 4, HagCancel = 0, HagOffer = 1, KeysAmount = 0 };
static unsigned char pictures[512];
static int keys[8], key_at, polls;
#undef V32
#undef G
#define V32(which) V32_##which
#define V32_P_CASH balance
#define V32_P_BUTTONS 0
#define VP(which) pictures
#define G(op, a, b, c, d) op(a)
static int F_POLL(int a) { assert(++polls < 100); return 0; }
static int F_RELEASE(int a) { return 0; }
static int F_CLICK(int a) { return 0; }
static int F_KEY(int a) { return keys[key_at] >= 0; }
static int F_GETKEY(int a) { return keys[key_at++]; }
static void KeyTranslateGuest(int context) {}
static void put_face(unsigned char *work) {}
static void draw_column(const char *text, int a, int b, unsigned char *p, int c, int d, int e, int f, int g, int h, int i, int j) {}
static int line_height(int lettering) { return 8; }
static void hag_button(unsigned char *work, int b, int down, int fixed) {}
static void hag_amount(unsigned char *work, int amount) {}
static void show(unsigned char *work, int x, int y, int w, int h) {}
static int hag_in(int b) { return 0; }
static int amount_step(int amount) { return 5; }
static unsigned host_ticks_ms(void) { return 0; }
'@
$cases = @'
static void check(int initial, int first, int extra, int winner, int sold) {
    enum { Item = 141, Other = 42, Bid = 250 };
    memset(&offer, 0, sizeof offer);
    memset(&visit, 0, sizeof visit);
    memset(&kept, 0, sizeof kept);
    memset(guest_stock, 0, sizeof guest_stock);
    balance = 750; visit.held = Bid; visit.winner = winner; visit.state = Result;
    visit.bidding = 1; visit.bid_class = 2;
    dialogs = wins = deliveries = redraws = 0; message = NULL;
    kept.stock[Item] = 4; kept.stock[Other] = 1;
    guest_stock[Item] = initial; guest_stock[Other] = 3;
    /* A deliverable first line must also be untouched on refusal. */
    offer.line_count = extra ? 3 : 2;
    offer.line[0].item = Other; offer.line[0].quantity = 1;
    offer.line[1].item = Item; offer.line[1].quantity = first;
    offer.line[2].item = Item; offer.line[2].quantity = extra;
    for (int i = 0; i < offer.line_count; ++i) offer.line[i].condition = 81;
    announce();
    assert(balance == (sold ? 750 : 1000) && !visit.held && visit.state == Idle && redraws == 1);
    assert(guest_stock[Other] == 3 + sold && kept.stock[Other] == 1 - sold);
    assert(guest_stock[Item] == initial + sold * (first + extra));
    assert(kept.stock[Item] == 4 - sold * (first + extra));
    assert(deliveries == sold * (1 + first + extra) && wins == sold);
    assert((dialogs != 0) == sold);
    if (sold) assert(message && strstr(message, "added"));
    else if (winner == 0) assert(message && strstr(message, "refunded"));
    else assert(!message);
}
static int sell(int a, int b, int c, int highest) {
    int script[] = { a, b, c, -1 };
    memcpy(keys, script, sizeof script);
    key_at = polls = 0;
    return haggle_dialog("Sell?", 120, 100, highest);
}
int main(void) {
    assert(sell(0x1b, -1, -1, 200) == -1);       /* Escape */
    assert(sell(0x0d, -1, -1, 200) == 120);      /* Enter */
    assert(sell(0, 0x4b, 0x0d, 100) == 120);     /* an extended key is read whole and ignored */
    assert(sell('x', 0x1b, -1, 100) == -1);
    puts("Passed four Micky sell-question cases.");
    check(98, 1, 0, 0, 1);
    check(99, 1, 0, 0, 0);
    check(98, 2, 0, 0, 0);
    check(97, 1, 1, 0, 1);
    check(98, 1, 1, 0, 0);
    check(99, 1, 1, Rival, 0);
    puts("Passed six Micky purchase cases.");
    return 0;
}
'@
try {
    @($header, (Get-Function 'lot_fits_pool'), (Get-Function 'announce'), (Get-Function 'haggle_dialog'), $cases) |
        Set-Content -LiteralPath $src -Encoding ascii
    & $Compiler -std=c11 $src -o $exe
    if ($LASTEXITCODE) { throw "Compiler failed ($LASTEXITCODE)" }
    & $exe
    if ($LASTEXITCODE) { throw "Micky purchase regression failed ($LASTEXITCODE)" }
} finally {
    foreach ($file in @($exe, $src)) {
        if (Test-Path -LiteralPath $file) { Remove-Item -LiteralPath $file }
    }
    if (!(Get-ChildItem -LiteralPath $work.FullName -Force)) { Remove-Item -LiteralPath $work.FullName }
}
