// stage1 fix: makes host64-dbg.c from x64\host\host64.c: dumps guest data segment, conventional memory and
// DOS-allocated blocks at every read from quick.sav (and at open, close, fault) into JA_DUMP_DIR.
const fs = require('fs');
const src = process.argv[2], dst = process.argv[3];
let s = fs.readFileSync(src, 'utf8');
function rep(a, b) { if (!s.includes(a)) throw new Error('anchor ' + a); s = s.replace(a, b); }
const NL = '\\n', BS = '\\\\';
rep('static HANDLE files[32];', `static HANDLE files[32];
/* stage1 fix: differential dumps */
static int dbg_save_handle = -1, dbg_reads = 0;
static struct { uint32_t base, size; } dbg_blocks[256]; static int dbg_nblocks;
static void dbg_dump(const char *tag);
`);
rep('fprintf(stderr, "Opened DOS file %s as %d' + NL + '", path, i);', `fprintf(stderr, "Opened DOS file %s as %d${NL}", path, i);
            if (strstr(path, "quick.sav") && !mode) { dbg_save_handle = i; dbg_dump("open"); }`);
rep(`    case 0x3e:
        if (handle < 5`, `    case 0x3e:
        if ((int)handle == dbg_save_handle) { dbg_dump("close"); dbg_save_handle = -1; }
        if (handle < 5`);
rep(`    case 0x3f:
        if (handle >= 32`, `    case 0x3f:
        if ((int)handle == dbg_save_handle) { char t[32]; sprintf(t, "r%03d", dbg_reads); dbg_dump(t);
            fprintf(stderr, "SAVEREAD %d count %u dest %08X${NL}", dbg_reads++, count, r->edx); }
        if (handle >= 32`);
rep(`        if (block) r->eax = P32(block);`, `        if (block) { r->eax = P32(block); if (dbg_nblocks < 256) { dbg_blocks[dbg_nblocks].base = r->eax; dbg_blocks[dbg_nblocks++].size = (uint32_t)bytes; }
            fprintf(stderr, "DOSALLOC %08X size %08X${NL}", r->eax, (uint32_t)bytes); }`);
rep(`    fprintf(stderr, "Guest fault %08lX`, `    dbg_dump("fault");
    fprintf(stderr, "Guest fault %08lX`);
s += `
static void dbg_dump(const char *tag)
{
    const char *dir = getenv("JA_DUMP_DIR"); if (!dir) return;
    char path[MAX_PATH]; sprintf(path, "%s${BS}dump-%s.bin", dir, tag);
    FILE *f = fopen(path, "wb"); if (!f) return;
    uint32_t regs[2][2] = { { P32(&guest_intro_skip) - 0x5dc4, 0x2aa730 }, { P32(conventional), 0x10000 } };
    for (int i = 0; i < 2; ++i) { fwrite(regs[i], 4, 2, f); fwrite(G(regs[i][0]), 1, regs[i][1], f); }
    for (int i = 0; i < dbg_nblocks; ++i) { fwrite(&dbg_blocks[i], 4, 2, f); fwrite(G(dbg_blocks[i].base), 1, dbg_blocks[i].size, f); }
    fclose(f);
}
`;
fs.writeFileSync(dst, s);
