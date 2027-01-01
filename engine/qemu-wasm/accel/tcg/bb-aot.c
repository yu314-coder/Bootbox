/*
 * Bootbox: guest code translated in advance.
 *
 * A pack holds units: groups of guest blocks (TBs) that were translated on a build machine by an optimizing
 * compiler, one wasm function per unit, and an index with each block's guest bytes. When a block turns hot, its
 * bytes are looked up in the index; if every block of the unit is found in guest memory exactly as it was
 * recorded, the unit's function takes the place of the code this engine would compile. Every block of a unit
 * exists as a live TB, so writes to guest code are noticed as usual: invalidating one marks the unit broken and
 * makes the vCPUs leave it. The functions change nothing the engine cannot take over: whatever they do not
 * handle (a TLB miss, an unusual helper) leaves with the state of the start of that instruction.
 *
 * More units are made while the guest runs (bb_aot_live): the operations of a region that proved hot go to a worker of
 * the page (unitc.js) through a buffer in shared memory, and the units it makes of them come back the same way and are
 * added to the tables. The vCPUs never wait for it: they run their own code until a unit is there.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "qemu/osdep.h"
#include "qemu/memalign.h"
#include "qemu/thread.h"
#include "cpu.h"
#include "exec/exec-all.h"
#include "exec/ram_addr.h"
#include "exec/helper-proto-common.h"
#include "tcg/tcg.h"
#include "tb-jmp-cache.h"
#include "internal-common.h"
#include "internal-target.h"

void bb_aot_invalidated(TranslationBlock *tb);
bool bb_aot_known(const TranslationBlock *tb);
int bb_aot_enter(CPUState *cpu, const void *tc_ptr, uint32_t *idx, uint32_t (*ents)[2], int *nents);

#if defined(EMSCRIPTEN) && !defined(CONFIG_TCG_INTERPRETER)
#include "../../tcg/wasm32.h"
#include <emscripten/em_js.h>
#include <emscripten/em_asm.h>

struct aot_mem { uint32_t tc, tb; };
struct aot_unit {                                   /* read by the pack's code: struct unit */
    uint32_t broken, lookup, jmpoff, jcarr, fpr, fpz, fpd, fn; /* fn: the helpers' functions */
    struct aot_mem m[];
};
struct aot_imem { int32_t d; uint32_t size, icount, flags, cs, entry, code, hash; };
struct aot_funit { uint32_t n, first, off, len, mem; };   /* in the file: its blocks, its wasm module, bytes of constants */
struct aot_iunit { uint32_t n, first, gen, fails, off, len, base; };  /* gen: the flush generation it is bound in, + 1 */

#define AOT_MAXU 16384                              /* units, blocks: room for those made while the guest runs */
#define AOT_MAXM 131072
#define AOT_MAXFN 1024
#define AOT_TEXT (4u << 20)
#define AOT_BACK (4u << 20)

int bb_aot;
int bb_aot_live;
/* shared with the worker, which finds the fields by their place */
static struct {
    uint32_t lock;                                  /* text and tlen: held for a copy only */
    uint32_t text, tlen;                            /* to the worker: its buffer, bytes in it */
    uint32_t back, blen;                            /* from the worker: its buffer, bytes of units in it; 0: free */
    uint32_t nu, nfn;                               /* numbers taken by the pack of the app */
    uint32_t dropped;
} aot_mail;
uint32_t bb_aot_epoch;                              /* counts the additions */
static uint32_t *aot_tc;                            /* member -> the block it was made from, 0 for the app's pack */
uint32_t bb_aot_stats[6];                           /* entered, bound, not found, bytes differ, no block, unbound */
static struct aot_unit **aot_tab;                   /* the bound units, by number: the pack's UT */
static struct aot_iunit *aot_units;
static struct aot_imem *aot_mem;
static uint32_t *aot_ht, aot_hmask, aot_nm, aot_nu; /* open addressing: member + 1 */
static uint32_t *aot_uof;                           /* member -> unit */
static QemuMutex aot_lock;
static uint32_t *aot_fn, aot_nfn;                     /* helpers the pack calls, and their names */
static const char **aot_fname;
static uint32_t aot_said;                            /* the message that it is used was printed */
static int aot_state;                               /* 0: not loaded, 1: ready, -1: none */

EM_JS(int, bb_aot_js_index, (uint32_t lenp), {
        try {
            const x = new XMLHttpRequest();
            x.open("GET", new URL((globalThis.__bbAotBase || "") + "pack.idx", self.location.href).href, false);   /* next to the engine */
            x.responseType = "arraybuffer";
            x.send();
            if (x.status !== 200) { return 0; }
            const b = new Uint8Array(x.response), p = _malloc(b.length + 16);
            HEAPU8.set(b, p >>> 0);
            new DataView(HEAP8.buffer).setUint32(lenp >>> 0, b.length, true);
            return p;
        } catch (e) { return 0; }
});
/* unit u's function for its entry block k in this thread's table; 0: it cannot be had */
EM_JS(int, bb_aot_js_func, (int u, int k, uint32_t mod, uint32_t len, uint32_t base, uint32_t ut), {
        const all = Module.__bbAotInst || (Module.__bbAotInst = new Map());
        let i = all.get(u);
        if (i === undefined) {
            i = null;
            /* a small C stack of this thread's own: few units need one */
            if (!Module.__bbAotSp) { Module.__bbAotSp = new WebAssembly.Global({ value: "i32", mutable: true }, (_malloc(16384) + 16368) & -16); }
            try {
                const g = (v) => new WebAssembly.Global({ value: "i32", mutable: false }, v | 0);
                const m = new WebAssembly.Module(HEAPU8.slice(mod >>> 0, (mod >>> 0) + len));
                i = new WebAssembly.Instance(m, {
                    env: { memory: wasmMemory, __indirect_function_table: wasmTable, __memory_base: g(base), __table_base: g(0),
                           __stack_pointer: Module.__bbAotSp },
                    "GOT.mem": { UT: new WebAssembly.Global({ value: "i32", mutable: true }, ut | 0) } }).exports;
            } catch (e) { err("[aot] " + e); }
            all.set(u, i);
        }
        const f = i && i["u" + u + "_" + k];
        return f ? addFunction(f, "ii") : 0;
});

/* for the test page: what became of a unit (only where the page asks for it) */
EM_JS(void, bb_aot_note, (int what, int u, int k, uint32_t pc), {
        if (globalThis.__aotnote) { globalThis.__aotnote(what, u, k, pc >>> 0); }
});

/*
 * The AVX enable bit decides only whether VEX instructions are legal. A block recorded without the bit holds none (pack.py
 * clears it then) and is the same code with AVX on or off.
 */
#define AOT_ANY HF_AVX_EN_MASK
static inline bool aot_flags_ok(uint32_t flags, const struct aot_imem *m)
{
    return !((flags ^ m->flags) & ~(m->flags & AOT_ANY ? 0 : AOT_ANY));
}

static uint32_t aot_hash(const uint8_t *p, uint32_t n, uint32_t flags)
{
    uint32_t h = 2166136261u ^ (flags & ~AOT_ANY);
    for (uint32_t i = 0; i < n; i++) {
        h = (h ^ p[i]) * 16777619u;
    }
    return h ^ n;
}

static void __attribute__((constructor)) aot_init(void)
{
    qemu_mutex_init(&aot_lock);
}

/* adds the units of a file or message: magic, units, members, bytes of guest code, bytes of names; then those, and the wasm modules */
static bool aot_add(const uint32_t *p, uint32_t len)
{
    if (len < 20 || p[0] != 0x32544f41 || aot_nu + p[1] > AOT_MAXU || aot_nm + p[2] > AOT_MAXM) {
        return false;
    }
    const struct aot_funit *fu = (const struct aot_funit *)(p + 5);
    const struct aot_imem *fm = (const struct aot_imem *)(fu + p[1]);
    const uint8_t *code = (const uint8_t *)(fm + p[2]);
    const char *q = (const char *)code + p[3], *end = q + p[4];
    uint32_t bytes = 0;

    for (uint32_t i = 0; i < p[1]; i++) {
        struct aot_iunit *U = &aot_units[aot_nu + i];
        U->n = fu[i].n;
        U->first = aot_nm + fu[i].first;
        U->off = (uint32_t)(uintptr_t)p + fu[i].off;
        U->len = fu[i].len;
        U->base = bytes;
        bytes += ROUND_UP(fu[i].mem + 16, 64);
    }
    uint32_t base = (uint32_t)(uintptr_t)qemu_memalign(64, bytes + 64);
    memset((void *)(uintptr_t)base, 0, bytes + 64);
    while (q < end && *q && aot_nfn < AOT_MAXFN) {  /* names, each with its 0 */
        aot_fname[aot_nfn++] = q;
        q += strlen(q) + 1;
    }
    for (uint32_t i = 0; i < p[1]; i++) {
        struct aot_iunit *U = &aot_units[aot_nu + i];
        U->base += base;
        for (uint32_t k = U->first; k < U->first + U->n; k++) {
            struct aot_imem *m = &aot_mem[k];
            *m = fm[k - aot_nm];
            aot_tc[k] = m->hash;
            m->code += (uint32_t)(uintptr_t)code;
            aot_uof[k] = aot_nu + i;
            m->hash = aot_hash((const uint8_t *)(uintptr_t)m->code, m->size, m->flags);
        }
    }
    smp_wmb();                                      /* whoever finds one in the table below sees all of it */
    for (uint32_t k = aot_nm; k < aot_nm + p[2]; k++) {
        if (aot_mem[k].entry) {
            uint32_t h = aot_mem[k].hash & aot_hmask;
            while (aot_ht[h]) {
                h = (h + 1) & aot_hmask;
            }
            qatomic_set(&aot_ht[h], k + 1);
        }
    }
    aot_nu += p[1];
    qatomic_store_release(&aot_nm, aot_nm + p[2]);
    return true;
}

/* the worker that makes units, started by the page: the vCPUs have no time for events */
static void aot_worker(void)
{
    aot_mail.text = (uint32_t)(uintptr_t)g_malloc(AOT_TEXT);
    aot_mail.back = (uint32_t)(uintptr_t)g_malloc(AOT_BACK);
    aot_mail.nu = aot_nu;
    aot_mail.nfn = aot_nfn;
    smp_mb();
    MAIN_THREAD_ASYNC_EM_ASM(({
            try {
                const w = new Worker(new URL(scriptDirectory + "unitc.js", self.location.href));
                w.onerror = (e) => err("[units] " + (e.message || e.type));
                w.onmessage = (e) => err(e.data);
                w.postMessage({ memory: wasmMemory, mail: $0 >>> 0, cap: $1 });
                globalThis.__bbUnitWorker = w;
            } catch (e) { err("[units] " + e); }
    }), (uint32_t)(uintptr_t)&aot_mail, AOT_BACK);
}

static bool aot_load(void)
{
    int st = qatomic_read(&aot_state);
    if (st) {
        return st > 0;
    }
    qemu_mutex_lock(&aot_lock);
    if (!aot_state) {
        uint32_t len = 0;
        uint32_t *p = (uint32_t *)bb_aot_js_index((uint32_t)(uintptr_t)&len);
        aot_units = g_new0(struct aot_iunit, AOT_MAXU);
        aot_tab = g_new0(struct aot_unit *, AOT_MAXU);
        aot_mem = g_new0(struct aot_imem, AOT_MAXM);
        aot_uof = g_new0(uint32_t, AOT_MAXM);
        aot_tc = g_new0(uint32_t, AOT_MAXM);
        aot_fname = g_new0(const char *, AOT_MAXFN);
        aot_fn = g_new0(uint32_t, AOT_MAXFN);
        aot_hmask = pow2ceil(AOT_MAXM * 2) - 1;
        aot_ht = g_new0(uint32_t, aot_hmask + 1);
        bool ok = p && aot_add(p, len);
        if (!ok && !bb_aot_live) {
            fprintf(stderr, "Code translated in advance: the file could not be read\n");
        }
        if (bb_aot_live) {
            aot_worker();
        }
        qatomic_store_release(&aot_state, ok || bb_aot_live ? 1 : -1);
    }
    qemu_mutex_unlock(&aot_lock);
    return aot_state > 0;
}

/* a hot region's text for the worker; lost when its buffer is full */
void bb_aot_tell(const char *text, uint32_t n);
void bb_aot_tell(const char *text, uint32_t n)
{
    if (!aot_load() || !aot_mail.text) {
        return;
    }
    while (qatomic_xchg(&aot_mail.lock, 1)) {
        cpu_relax();
    }
    if (aot_mail.tlen + n <= AOT_TEXT) {
        memcpy((char *)(uintptr_t)aot_mail.text + aot_mail.tlen, text, n);
        aot_mail.tlen += n;
    } else {
        aot_mail.dropped++;
    }
    qatomic_store_release(&aot_mail.lock, 0);
}

/* units from the worker are added; *from..return value: the members that are new to this vCPU */
uint32_t bb_aot_poll(uint32_t from);
uint32_t bb_aot_poll(uint32_t from)
{
    uint32_t n = qatomic_load_acquire(&aot_mail.blen);
    if (n && !qemu_mutex_trylock(&aot_lock)) {
        n = aot_mail.blen;
        if (n) {
            uint32_t *p = g_malloc(ROUND_UP(n, 16));    /* stays: modules and guest code are used from here */
            memcpy(p, (void *)(uintptr_t)aot_mail.back, n);
            if (!aot_add(p, n)) {
                g_free(p);
            }
            qatomic_store_release(&aot_mail.blen, 0);
            qatomic_inc(&bb_aot_epoch);
        }
        qemu_mutex_unlock(&aot_lock);
    }
    return qatomic_load_acquire(&aot_nm);
}
/* the block member k was made from, if control can enter its unit there */
uint32_t bb_aot_member(uint32_t k);
uint32_t bb_aot_member(uint32_t k)
{
    return aot_mem[k].entry ? aot_tc[k] : 0;
}
bool bb_aot_mail_waiting(void);
bool bb_aot_mail_waiting(void)
{
    return qatomic_read(&aot_mail.blen) != 0;
}

static bool aot_same(const TranslationBlock *tb, const struct aot_imem *m)
{
    tb_page_addr_t a = tb_page_addr0(tb);
    return tb->size == m->size && tb->icount == m->icount && aot_flags_ok(tb->flags, m) && tb->cs_base == m->cs &&
           tb_page_addr1(tb) == -1 && a != -1 && !memcmp(qemu_map_ram_ptr(NULL, a), (const uint8_t *)(uintptr_t)m->code, m->size);
}

TranslationBlock *bb_tb_find(CPUState *cpu, vaddr pc, uint64_t cs_base, uint32_t flags, uint32_t cflags);

/* all blocks of unit u, whose first block is at guest address base, live and unchanged; m receives them */
static bool aot_members(CPUState *cpu, uint32_t u, vaddr base, uint32_t flags, uint32_t cflags, struct aot_mem *out, bool gen)
{
    for (uint32_t k = 0; k < aot_units[u].n; k++) {
        const struct aot_imem *m = &aot_mem[aot_units[u].first + k];
        vaddr pc = base + (int64_t)m->d;
        uint32_t fl_m = m->flags & AOT_ANY ? m->flags : m->flags | (flags & AOT_ANY);
        void *host;
        /*
         * First of all, quietly: the guest did not go to this address, so it must not get a page fault for it, and both
         * the search and the translation below would raise one.
         */
        int fl = probe_access_flags(cpu_env(cpu), pc, 1, MMU_INST_FETCH, cpu_mmu_index(cpu_env(cpu), true), true, &host, 0);
        if (fl || !host) {
            bb_aot_stats[3]++;
            return false;
        }
        TranslationBlock *tb = bb_tb_find(cpu, pc, m->cs, fl_m, cflags);
        if (!tb && gen) {
            if (memcmp(host, (const uint8_t *)(uintptr_t)m->code, m->size)) {
                bb_aot_stats[3]++;
                return false;
            }
            mmap_lock();
            tb = tb_gen_code(cpu, pc, m->cs, fl_m, cflags);
            mmap_unlock();
        }
        if (!tb) {
            bb_aot_stats[4]++;
            return false;
        }
        if (!aot_same(tb, m)) {
            bb_aot_stats[3]++;
            return false;
        }
        if (out) {
            out[k].tc = (uint32_t)(uintptr_t)tb->tc.ptr;
            out[k].tb = (uint32_t)(uintptr_t)tb;
        }
    }
    return true;
}

uint32_t bb_tb_flush_gen(void);

/* is tb a block that control may enter a unit at? Then it stays out of regions, so that jumps to it get there. */
bool bb_aot_known(const TranslationBlock *tb)
{
    if (qatomic_read(&tb->bb_aot)) {
        return true;
    }
    if (!bb_aot || !aot_load() || !(tb->cflags & CF_PCREL) || tb_page_addr0(tb) == -1 || tb_page_addr1(tb) != -1) {
        return false;
    }
    uint32_t h = aot_hash(qemu_map_ram_ptr(NULL, tb_page_addr0(tb)), tb->size, tb->flags);
    for (uint32_t s = h & aot_hmask; aot_ht[s]; s = (s + 1) & aot_hmask) {
        const struct aot_imem *m = &aot_mem[aot_ht[s] - 1];
        if (m->hash == h && aot_same(tb, m) && aot_units[aot_uof[aot_ht[s] - 1]].fails <= 40) {
            return true;
        }
    }
    return false;
}
uint32_t bb_helper_find(const char *name);              /* tcg/tcg.c */

/* the unit's blocks exist, so each helper they call has been seen by the translator */
static void aot_helpers(void)
{
    for (uint32_t i = 0; i < aot_nfn; i++) {
        if (!qatomic_read(&aot_fn[i])) {
            qatomic_set(&aot_fn[i], bb_helper_find(aot_fname[i]));
        }
    }
}

/*
 * The block at tc_ptr is about to be compiled on this vCPU (its pc is env's). Returns the function that runs it, already in
 * this thread's table, with *idx its number in the unit and the unit's other entry blocks in *ents (tc, number), or 0.
 */
int bb_aot_enter(CPUState *cpu, const void *tc_ptr, uint32_t *idx, uint32_t (*ents)[2], int *nents)
{
    TranslationBlock *tb = tcg_tb_lookup((uintptr_t)tc_ptr);
    CPUArchState *env = cpu_env(cpu);
    uint64_t cs;
    uint32_t flags;
    vaddr pc;

    if (!aot_load() || !tb || !(tb->cflags & CF_PCREL) || tb_page_addr0(tb) == -1 || tb_page_addr1(tb) != -1 ||
        !wasm32_tb_state || !wasm32_fp_inline) {
        return 0;
    }
    uint32_t h = aot_hash(qemu_map_ram_ptr(NULL, tb_page_addr0(tb)), tb->size, tb->flags);
    cpu_get_tb_cpu_state(env, &pc, &cs, &flags);
    if (flags != tb->flags) {
        bb_aot_note(6, tb->size, tb->icount, pc);
        return 0;
    }
    for (uint32_t s = h & aot_hmask; aot_ht[s]; s = (s + 1) & aot_hmask) {
        uint32_t i = aot_ht[s] - 1, u = aot_uof[i], gen = bb_tb_flush_gen() + 1;
        struct aot_iunit *U = &aot_units[u];
        const struct aot_imem *m = &aot_mem[i];
        vaddr base = pc - (int64_t)m->d;
        if (m->hash != h || !aot_same(tb, m) || U->fails > 40) {
            continue;
        }
        struct aot_unit *R = qatomic_read(&aot_tab[u]);
        if (!R || U->gen != gen || R->broken) {
            bb_aot_note(7, u, i - U->first, pc);
            if (!aot_members(cpu, u, base, flags, tb->cflags, NULL, true)) {
                bb_aot_note(2, u, i - U->first, pc);
                U->fails++;
                continue;
            }
            R = g_malloc0(sizeof(*R) + U->n * sizeof(R->m[0]));
            R->lookup = (uint32_t)(uintptr_t)helper_lookup_tb_ptr;
            R->jmpoff = offsetof(TranslationBlock, jmp_target_addr);
            R->jcarr = offsetof(CPUJumpCache, array);
            R->fpr = wasm32_fp_inline->round_off;
            R->fpz = wasm32_fp_inline->ftz_off;
            R->fpd = wasm32_fp_inline->daz_off;
            R->fn = (uint32_t)(uintptr_t)aot_fn;
            aot_helpers();
            qemu_mutex_lock(&aot_lock);
            struct aot_unit *now = aot_tab[u];
            if (now && U->gen == gen && !now->broken) {
                g_free(R);                              /* another vCPU was first */
                R = now;
            } else if (aot_members(cpu, u, base, flags, tb->cflags, R->m, false)) {
                for (uint32_t k = 0; k < U->n; k++) {
                    TranslationBlock *t = (TranslationBlock *)(uintptr_t)R->m[k].tb;
                    qatomic_set(&t->bb_aot, (uint32_t)(uintptr_t)&R->broken);
                }
                smp_mb();                               /* pairs with do_tb_phys_invalidate */
                for (uint32_t k = 0; k < U->n; k++) {
                    if (tb_cflags((TranslationBlock *)(uintptr_t)R->m[k].tb) & CF_INVALID) {
                        R->broken = 1;
                    }
                }
                qatomic_set(&aot_tab[u], R);            /* a unit replaced here may still be running: not freed */
                U->gen = gen;
                bb_aot_stats[1]++;
                bb_aot_note(1, u, i - U->first, pc);
            } else {
                g_free(R);
                R = NULL;
            }
            qemu_mutex_unlock(&aot_lock);
            if (!R) {
                U->fails++;
                continue;
            }
        }
        uint32_t me = i - U->first;
        if (R->broken || R->m[me].tc != (uint32_t)(uintptr_t)tc_ptr) {
            bb_aot_note(3, u, me, pc);
            continue;                                   /* the same code a second time in memory: compiled as usual */
        }
        int f = bb_aot_js_func(u, me, U->off, U->len, U->base, (uint32_t)(uintptr_t)&aot_tab);
        if (f <= 0) {
            U->fails = 1000;                            /* this unit cannot be had; the others can */
            continue;
        }
        *nents = 0;                                     /* each entry block has a function of its own */
        *idx = me;
        if (!bb_aot_live && !qatomic_xchg(&aot_said, 1)) {
            fprintf(stderr, "Fast mode: this program runs code translated in advance\n");
        }
        bb_aot_stats[0]++;
        bb_aot_note(0, u, me, pc);
        return f;
    }
    bb_aot_stats[2]++;
    bb_aot_note(4, tb->size, tb->icount, pc);
    return 0;
}

/* tb is being invalidated: a unit it belongs to must not be entered again, and the vCPUs in it leave */
void bb_aot_invalidated(TranslationBlock *tb)
{
    smp_mb();
    uint32_t w = qatomic_read(&tb->bb_aot);
    if (w && !qatomic_xchg((uint32_t *)(uintptr_t)w, 1)) {
        CPUState *cpu;
        bb_aot_stats[5]++;
        bb_aot_note(5, 0, 0, tb->size);
        CPU_FOREACH(cpu) {
            qatomic_set(&cpu->neg.icount_decr.u16.high, -1);
        }
    }
}
#endif
