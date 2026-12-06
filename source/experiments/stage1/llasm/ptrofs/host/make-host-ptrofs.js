// Makes host-ptrofs.c from x64\host\host64.c (stage 1 ptrofs experiment). Each change is marked "ptrofs:".
// usage: node make-host-ptrofs.js <host64.c> <host-ptrofs.c>
const fs = require("fs");
let s = fs.readFileSync(process.argv[2], "utf8").replace(/\r\n/g, "\n");
function rep(a, b) {
    if (!s.includes(a)) { console.error("MISSING: " + a.slice(0, 80)); process.exit(1); }
    s = s.replace(a, b);
}
rep(`/* Stage 1 experiment: minimal 64-bit Windows host`, `/* Stage 1 ptrofs experiment: generated from x64\\host\\host64.c by make-host-ptrofs.js for the llasm
   -ptrofs build. Guest addresses are offsets from pointer_offset (= cpu->_pointer_offset); the guest 4 GB
   window lies above 4 GB. Every change against host64.c is marked "ptrofs:". Original header follows.

   Stage 1 experiment: minimal 64-bit Windows host`);
rep(`#define G(address) ((void *)(uintptr_t)(uint32_t)(address))

static uint32_t P32(const void *pointer)
{
    if ((uint64_t)(uintptr_t)pointer >> 32) {
        fprintf(stderr, "Host pointer %p does not fit a 32-bit guest address\\n", pointer);
        ExitProcess(102);
    }
    return (uint32_t)(uintptr_t)pointer;
}`, `/* ptrofs: guest address <-> host pointer. pointer_offset is the host address of guest address 0. */
uint64_t pointer_offset;
#define G(address) ((void *)(uintptr_t)(pointer_offset + (uint32_t)(address)))

static uint32_t P32(const void *pointer)
{
    uint64_t offset = (uint64_t)(uintptr_t)pointer - pointer_offset;
    if (!pointer) return 0;
    if ((uint64_t)(uintptr_t)pointer < pointer_offset || offset >> 32) {
        fprintf(stderr, "Host pointer %p is outside the guest window at %p\\n", pointer, (void *)(uintptr_t)pointer_offset);
        ExitProcess(102);
    }
    return (uint32_t)offset;
}

/* ptrofs: DOS memory blocks (int 21h AH=48h) come from an arena reserved inside the guest window,
   committed in 64 KB steps (host64.c: VirtualAlloc(NULL, ...), also 64 KB granular and zeroed). */
static unsigned char *arena_base, *arena_next, *arena_end;

static void *guest_alloc(size_t bytes)
{
    size_t size = (bytes + 0xffff) & ~(size_t)0xffff;
    if (!arena_base || size > (size_t)(arena_end - arena_next)) return NULL;
    void *block = VirtualAlloc(arena_next, size, MEM_COMMIT, PAGE_READWRITE);
    if (block) arena_next += size;
    return block;
}`);
rep(`        void *block = bytes ? VirtualAlloc(NULL, bytes, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE) : NULL;`,
    `        void *block = bytes ? guest_alloc(bytes) : NULL;   /* ptrofs: inside the guest window */`);
// main: VGA/PSP mapping and the executable tile buffer replaced
const start = s.indexOf(`    video = VirtualAlloc((void *)0xa0000, 0x20000`);
const endMarker = `    uint16_t env_segment = (uint16_t)((uintptr_t)env >> 4);\n`;
const end = s.indexOf(endMarker);
if (start < 0 || end < 0) { console.error("MISSING main block"); process.exit(1); }
s = s.slice(0, start) + `    if (setup_guest_window()) return 101;   /* ptrofs: window, low memory, arena, pointer initialization */
    video = G(0xa0000);                      /* ptrofs: VGA at guest 0xA0000 = pointer_offset + 0xA0000 */
    unsigned char *psp = G(0x20000);         /* ptrofs: the first block host64.c tries */
    /* ptrofs: no executable tile buffer; tile programs are interpreted (glue-ptrofs.c ja_tile_program) */
    conventional = psp;
    unsigned char *env = psp + 0x1000;
    uint16_t env_segment = (uint16_t)(P32(env) >> 4);   /* ptrofs: segment of the guest address */
` + s.slice(end + endMarker.length);
rep(`static HANDLE first_thread;`, `static HANDLE first_thread;

/* ptrofs: the guest window. llasm -ptrofs keeps code and data in the exe image and stores their guest
   addresses as (host address - pointer_offset), so the window [pointer_offset, pointer_offset + 4 GB)
   must contain the image. The exe is linked with ASLR (high-entropy, above 4 GB); the window starts
   JA_PTROFS_GAP_MB (default 16) MB below the image, 64 KB aligned (moved in 1 MB steps if taken). Guest
   0-0x10FFFF is reserved there; 0x10000-0x10FFFF committed: PSP/environment, DOS conventional blocks, VGA
   at 0xA0000; guest 0-0xFFFF stays inaccessible like address 0 in a normal process. DOS blocks come from
   an arena reserved after the image. */
extern void glue_set_pointer_offset(uint64_t offset);   /* glue-ptrofs.c: cpu block + llasm pointer init */

static int setup_guest_window(void)
{
    uintptr_t image = (uintptr_t)GetModuleHandleA(NULL);
    const IMAGE_NT_HEADERS *nt = (const IMAGE_NT_HEADERS *)(image + ((const IMAGE_DOS_HEADER *)image)->e_lfanew);
    uintptr_t image_end = image + nt->OptionalHeader.SizeOfImage;
    const char *gap_text = getenv("JA_PTROFS_GAP_MB");
    uint64_t gap = (uint64_t)(gap_text ? strtoul(gap_text, NULL, 0) : 16) << 20;
    uintptr_t base = (image - gap) & ~(uintptr_t)0xffff;
    if (image < UINT64_C(0x100000000)) {
        fprintf(stderr, "ptrofs: image at %p is below 4 GB; link with /dynamicbase /highentropyva\\n", (void *)image);
        return 1;
    }
    if (gap < 0x200000 || image_end - base > UINT64_C(0xF0000000)) {
        fprintf(stderr, "ptrofs: bad window gap %llu MB\\n", (unsigned long long)(gap >> 20));
        return 1;
    }
    /* Only guest 0-0x10FFFF must be free and reserved (as SR's initialize_pointer_offset does); the rest of the
       gap may hold other allocations of the process. If the wanted start is taken, try 1 MB steps down, then up. */
    const uintptr_t low_size = 0x110000;
    uintptr_t wanted = base;
    void *low_block = NULL;
    for (int step = 0; step < 4096 && !low_block; ++step) {
        int64_t delta = step < 2048 ? -(int64_t)step : (int64_t)(step - 2047);
        base = wanted + (uintptr_t)(delta * 0x100000);
        if (base + low_size > image || image_end - base > UINT64_C(0xE0000000)) continue;
        low_block = VirtualAlloc((void *)base, low_size, MEM_RESERVE, PAGE_NOACCESS);
        if (low_block && low_block != (void *)base) { VirtualFree(low_block, 0, MEM_RELEASE); low_block = NULL; }
    }
    if (!low_block) {
        fprintf(stderr, "ptrofs: no free 1 MB + 128 KB for guest low memory below the image %p\\n", (void *)image);
        return 1;
    }
    if (base != wanted)
        fprintf(stderr, "ptrofs: %p was taken, window moved by %lld MB\\n", (void *)wanted,
                (long long)((int64_t)(base - wanted) >> 20));
    if (!VirtualAlloc((void *)(base + 0x10000), 0x100000, MEM_COMMIT, PAGE_READWRITE)) {
        fprintf(stderr, "ptrofs: could not commit guest low memory: %lu\\n", GetLastError());
        return 1;
    }
    pointer_offset = base;
    const char *arena_text = getenv("JA_PTROFS_ARENA_MB");
    size_t arena_size = (size_t)(arena_text ? strtoul(arena_text, NULL, 0) : 512) << 20;
    MEMORY_BASIC_INFORMATION info;
    for (uintptr_t at = (image_end + 0xffff) & ~(uintptr_t)0xffff;
         at + arena_size <= base + UINT64_C(0x100000000) && VirtualQuery((void *)at, &info, sizeof(info));
         at = ((uintptr_t)info.BaseAddress + info.RegionSize + 0xffff) & ~(uintptr_t)0xffff) {
        if (info.State != MEM_FREE || (uintptr_t)info.BaseAddress + info.RegionSize < at + arena_size) continue;
        arena_base = VirtualAlloc((void *)at, arena_size, MEM_RESERVE, PAGE_NOACCESS);
        if (arena_base) break;
    }
    if (!arena_base) {
        fprintf(stderr, "ptrofs: no room for the DOS memory arena in the guest window\\n");
        return 1;
    }
    arena_next = arena_base;
    arena_end = arena_base + arena_size;
    glue_set_pointer_offset(pointer_offset);
    fprintf(stderr, "ptrofs: guest window %p-%p, image %p-%p = guest %08X-%08X, "
            "VGA %p = guest 000A0000, arena %p = guest %08X (%u MB)\\n",
            (void *)base, (void *)(base + UINT64_C(0xFFFFFFFF)), (void *)image, (void *)image_end,
            P32((void *)image), (uint32_t)(image_end - base), G(0xa0000), (void *)arena_base, P32(arena_base),
            (unsigned)(arena_size >> 20));
    return 0;
}`);
// JA_PTROFS_BLOCK_LOW4G=1: reserve every free range below 4 GB before anything else runs, as on macOS arm64
// (__PAGEZERO covers the low 4 GB there). A host or guest pointer truncated to 32 bits then faults.
rep(`int main(void)
{
`, `static void block_low_4g(void)   /* ptrofs */
{
    MEMORY_BASIC_INFORMATION info;
    uint64_t blocked = 0;
    unsigned int regions = 0;
    for (uintptr_t at = 0x10000; at < UINT64_C(0x100000000) && VirtualQuery((void *)at, &info, sizeof(info));
         at = (uintptr_t)info.BaseAddress + info.RegionSize) {
        if (info.State != MEM_FREE) continue;
        uintptr_t start = ((uintptr_t)info.BaseAddress + 0xffff) & ~(uintptr_t)0xffff;
        uintptr_t end = (uintptr_t)info.BaseAddress + info.RegionSize;
        if (end > UINT64_C(0x100000000)) end = UINT64_C(0x100000000);
        if (end > start && VirtualAlloc((void *)start, end - start, MEM_RESERVE, PAGE_NOACCESS)) {
            blocked += end - start;
            ++regions;
        }
    }
    fprintf(stderr, "ptrofs: blocked %llu MB below 4 GB in %u ranges (JA_PTROFS_BLOCK_LOW4G)\\n",
            (unsigned long long)(blocked >> 20), regions);
}

int main(void)
{
    if (getenv("JA_PTROFS_BLOCK_LOW4G")) block_low_4g();
`);
// the fault report prints guest offsets of the window, not only image offsets
rep(`    uint32_t guest_esp = (uint32_t)cpu->R11;`, `    if (record->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && record->NumberParameters >= 2)   /* ptrofs */
        fprintf(stderr, "Guest address of the fault: %08llX (window at %p)\\n",
                (unsigned long long)(record->ExceptionInformation[1] - pointer_offset), (void *)(uintptr_t)pointer_offset);
    uint32_t guest_esp = (uint32_t)cpu->R11;`);
fs.writeFileSync(process.argv[3], s);
console.log("written " + process.argv[3]);
