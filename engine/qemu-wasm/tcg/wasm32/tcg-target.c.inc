/*
 * Tiny Code Generator for QEMU
 *
 * Copyright (c) 2018 SiFive, Inc
 * Copyright (c) 2008-2009 Arnaud Patard <arnaud.patard@rtp-net.org>
 * Copyright (c) 2009 Aurelien Jarno <aurelien@aurel32.net>
 * Copyright (c) 2008 Fabrice Bellard
 * Copyright (c) 2009, 2011 Stefan Weil
 *
 * Based on riscv/tcg-target.c.inc and tci/tcg-target.c
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL
 * THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */

#include "../wasm32.h"
#include <emscripten.h>
#include <ffi.h>
#include "../tcg-pool.c.inc"

static TCGConstraintSetIndex tcg_target_op_def(TCGOpcode op)
{
    switch (op) {
    case INDEX_op_goto_ptr:
        return C_O0_I1(r);

    case INDEX_op_ld8u_i32:
    case INDEX_op_ld8s_i32:
    case INDEX_op_ld16u_i32:
    case INDEX_op_ld16s_i32:
    case INDEX_op_ld_i32:
    case INDEX_op_ld8u_i64:
    case INDEX_op_ld8s_i64:
    case INDEX_op_ld16u_i64:
    case INDEX_op_ld16s_i64:
    case INDEX_op_ld32u_i64:
    case INDEX_op_ld32s_i64:
    case INDEX_op_ld_i64:
    case INDEX_op_not_i32:
    case INDEX_op_not_i64:
    case INDEX_op_neg_i32:
    case INDEX_op_neg_i64:
    case INDEX_op_ext8s_i32:
    case INDEX_op_ext8s_i64:
    case INDEX_op_ext16s_i32:
    case INDEX_op_ext16s_i64:
    case INDEX_op_ext8u_i32:
    case INDEX_op_ext8u_i64:
    case INDEX_op_ext16u_i32:
    case INDEX_op_ext16u_i64:
    case INDEX_op_ext32s_i64:
    case INDEX_op_ext32u_i64:
    case INDEX_op_ext_i32_i64:
    case INDEX_op_extu_i32_i64:
    case INDEX_op_bswap16_i32:
    case INDEX_op_bswap16_i64:
    case INDEX_op_bswap32_i32:
    case INDEX_op_bswap32_i64:
    case INDEX_op_bswap64_i64:
    case INDEX_op_extract_i32:
    case INDEX_op_extract_i64:
    case INDEX_op_sextract_i32:
    case INDEX_op_sextract_i64:
    case INDEX_op_extrl_i64_i32:
    case INDEX_op_extrh_i64_i32:
    case INDEX_op_ctpop_i32:
    case INDEX_op_ctpop_i64:
        return C_O1_I1(r, r);

    case INDEX_op_st8_i32:
    case INDEX_op_st16_i32:
    case INDEX_op_st_i32:
    case INDEX_op_st8_i64:
    case INDEX_op_st16_i64:
    case INDEX_op_st32_i64:
    case INDEX_op_st_i64:
        return C_O0_I2(r, r);

    case INDEX_op_div_i32:
    case INDEX_op_div_i64:
    case INDEX_op_divu_i32:
    case INDEX_op_divu_i64:
    case INDEX_op_rem_i32:
    case INDEX_op_rem_i64:
    case INDEX_op_remu_i32:
    case INDEX_op_remu_i64:
    case INDEX_op_add_i32:
    case INDEX_op_add_i64:
    case INDEX_op_sub_i32:
    case INDEX_op_sub_i64:
    case INDEX_op_mul_i32:
    case INDEX_op_mul_i64:
    case INDEX_op_and_i32:
    case INDEX_op_and_i64:
    case INDEX_op_andc_i32:
    case INDEX_op_andc_i64:
    case INDEX_op_eqv_i32:
    case INDEX_op_eqv_i64:
    case INDEX_op_nand_i32:
    case INDEX_op_nand_i64:
    case INDEX_op_nor_i32:
    case INDEX_op_nor_i64:
    case INDEX_op_or_i32:
    case INDEX_op_or_i64:
    case INDEX_op_orc_i32:
    case INDEX_op_orc_i64:
    case INDEX_op_xor_i32:
    case INDEX_op_xor_i64:
    case INDEX_op_shl_i32:
    case INDEX_op_shl_i64:
    case INDEX_op_shr_i32:
    case INDEX_op_shr_i64:
    case INDEX_op_sar_i32:
    case INDEX_op_sar_i64:
    case INDEX_op_rotl_i32:
    case INDEX_op_rotl_i64:
    case INDEX_op_rotr_i32:
    case INDEX_op_rotr_i64:
    case INDEX_op_setcond_i32:
    case INDEX_op_setcond_i64:
    case INDEX_op_deposit_i32:
    case INDEX_op_deposit_i64:
    case INDEX_op_clz_i32:
    case INDEX_op_clz_i64:
    case INDEX_op_ctz_i32:
    case INDEX_op_ctz_i64:
        return C_O1_I2(r, r, r);

    case INDEX_op_brcond_i32:
    case INDEX_op_brcond_i64:
        return C_O0_I2(r, r);

    case INDEX_op_add2_i32:
    case INDEX_op_add2_i64:
    case INDEX_op_sub2_i32:
    case INDEX_op_sub2_i64:
        return C_O2_I4(r, r, r, r, r, r);

    case INDEX_op_mulu2_i32:
    case INDEX_op_mulu2_i64:
    case INDEX_op_muls2_i32:
    case INDEX_op_muls2_i64:
        return C_O2_I2(r, r, r, r);

    case INDEX_op_movcond_i32:
    case INDEX_op_movcond_i64:
        return C_O1_I4(r, r, r, r, r);

    case INDEX_op_setcond2_i32:
        return C_O1_I4(r, r, r, r, r);
    case INDEX_op_brcond2_i32:
        return C_O0_I4(r, r, r, r);

    case INDEX_op_qemu_ld_a32_i32:
    case INDEX_op_qemu_ld_a64_i32:
        return C_O1_I1(r, r);

    case INDEX_op_bb_ld128_env:
    case INDEX_op_bb_st128_env:
        return C_O0_I1(r);
    case INDEX_op_qemu_ld_a32_i64:
    case INDEX_op_qemu_ld_a64_i64:
        return C_O1_I1(r, r);
    case INDEX_op_qemu_st_a32_i32:
    case INDEX_op_qemu_st_a64_i32:
        return C_O0_I2(r, r);
    case INDEX_op_qemu_st_a32_i64:
    case INDEX_op_qemu_st_a64_i64:
        return C_O0_I2(r, r);

    case INDEX_op_muluh_i32:
    case INDEX_op_mulsh_i32:
        return C_O1_I2(r, r, r);
    case INDEX_op_extract2_i32:
    case INDEX_op_extract2_i64:
        return C_O1_I2(r, r, r);

    default:
        g_assert_not_reached();
    }
}

static const int tcg_target_reg_alloc_order[TCG_TARGET_NB_REGS] = {
    TCG_REG_R0,
    TCG_REG_R1,
    TCG_REG_R2,
    TCG_REG_R3,
    TCG_REG_R4,
    TCG_REG_R5,
    TCG_REG_R6,
    TCG_REG_R7,
    TCG_REG_R8,
    TCG_REG_R9,
    TCG_REG_R10,
    TCG_REG_R11,
    TCG_REG_R12,
    TCG_REG_R13,
    TCG_REG_R14,
    TCG_REG_R15,
};

#define NUM_OF_IARG_REGS 5
static const int tcg_target_call_iarg_regs[NUM_OF_IARG_REGS] = {
   TCG_REG_R8,
   TCG_REG_R9,
   TCG_REG_R10,
   TCG_REG_R11,
   TCG_REG_R12,
};

static TCGReg tcg_target_call_oarg_reg(TCGCallReturnKind kind, int slot)
{
    tcg_debug_assert(kind == TCG_CALL_RET_NORMAL);
    tcg_debug_assert(slot >= 0 && slot < 128 / TCG_TARGET_REG_BITS);
    return TCG_REG_R0 + slot;
}

#ifdef CONFIG_DEBUG_TCG
static const char *const tcg_target_reg_names[TCG_TARGET_NB_REGS] = {
    "r00",
    "r01",
    "r02",
    "r03",
    "r04",
    "r05",
    "r06",
    "r07",
    "r08",
    "r09",
    "r10",
    "r11",
    "r12",
    "r13",
    "r14",
    "r15",
};
#endif

#define REG_INDEX_IARG_BASE 8
static const uint8_t tcg_target_reg_index[TCG_TARGET_NB_REGS] = {
    0, // TCG_REG_R0
    1, // TCG_REG_R1
    2, // TCG_REG_R2
    3, // TCG_REG_R3
    4, // TCG_REG_R4
    5, // TCG_REG_R5
    6, // TCG_REG_R6
    7, // TCG_REG_R7
    8, // TCG_REG_R8
    9, // TCG_REG_R9
    10, // TCG_REG_R10
    11, // TCG_REG_R11
    12, // TCG_REG_R12
    13, // TCG_REG_R13
    14, // TCG_REG_R14
    15, // TCG_REG_R15
};

#define BLOCK_PTR_IDX 16

#define CTX_IDX 0
#define TMP32_LOCAL_ENV_IDX 1
#define TMP32_LOCAL_0_IDX 2
#define TMP64_0_IDX 3
#define TMP64_1_IDX 4
#define TMP64_2_IDX 5
#define TMP64_3_IDX 6
#define TMP64_4_IDX 7

/*
 * Bootbox: TCG host registers live in wasm LOCALS (REG_LOCAL_BASE + reg), the block pointer in
 * BP_LOCAL_IDX. They used to be module globals - every register read/write a memory access the
 * browser can't keep in a machine register across the guest loads/stores around it (JSC 2x, V8 4x
 * slower on a TB-shaped microbenchmark). Globals were only needed because a TB is RESUMABLE: a
 * helper may unwind the wasm stack (coroutine fiber switch) and the TB is re-entered at the saved
 * block with fresh locals. So before every call that may unwind, the registers written so far are
 * spilled to their globals (and the resume block to global BLOCK_PTR_IDX); the prologue reloads
 * them only on a resume entry (do_init == 0). Pure helpers (inlined-float slow paths) never
 * unwind and need no spill. tune "regloc=0" restores the all-globals code.
 */
#define REG_LOCAL_BASE 8
#define BP_LOCAL_IDX 24
__thread uint32_t regs_written;

__thread bool env_cached = false;

// function index
#define RETURN_CALL_IDX 0
#define FUNC_HELPER_CALL_IDX 1
#define FUNC_CALL_LD_HELPER_IDX 2
#define FUNC_CALL_ST_HELPER_IDX 3

// table index
#define HELPER_TABLE_IDX 0

static inline void tcg_wasm_out8(TCGContext *s, uint32_t v)
{
    tcg_sub_out8(s, v);
}

static uintptr_t cur_wasm_ptr(TCGContext *s)
{
    return (uintptr_t)cur_sub_buf_ptr();
}

static void tcg_wasm_out_leb128_sint32_t(TCGContext *s, int32_t v) {
    bool more = true;
    bool negative = (v < 0);
    uint8_t b;
    uint32_t low7 = 0x7f;
    uint32_t uv = v;
    while (more) {
        b = uv & low7;
        uv >>= 7;
        if (negative)
            uv |= (~0 << (32 - 7));
        if (((uv == 0) && ((b & 0x40) == 0)) || ((uv == -1) && ((b & 0x40) != 0)))
            more = false;
        else
            b |= 0x80;
        tcg_wasm_out8(s, b);
    }
}

static void tcg_wasm_out_leb128_sint64_t(TCGContext *s, int64_t v) {
    bool more = true;
    bool negative = (v < 0);
    uint8_t b;
    uint64_t low7 = 0x7f;
    uint64_t uv = v;
    while (more) {
        b = uv & low7;
        uv >>= 7;
        if (negative)
            uv |= ((int64_t)(~0) << (64 - 7));
        if (((uv == 0) && ((b & 0x40) == 0)) || (((int64_t)uv == -1) && ((b & 0x40) != 0)))
            more = false;
        else
            b |= 0x80;
        tcg_wasm_out8(s, b);
    }
}

static void tcg_wasm_out_leb128_uint32_t(TCGContext *s, uint32_t v) {
    uint32_t low7 = 0x7f;
    uint8_t b;
    do {
        b = v & low7;
        v >>= 7;
        if (v != 0)
            b |= 0x80;
        tcg_wasm_out8(s, b);
    } while (v != 0);
}

static void tcg_wasm_out_op_br(TCGContext *s, int i)
{
    tcg_wasm_out8(s, 0x0c);
    tcg_wasm_out8(s, i);
}

static void tcg_wasm_out_op_if_noret(TCGContext *s)
{
    tcg_wasm_out8(s, 0x04);
    tcg_wasm_out8(s, 0x40);
}

/* an `if` that is hardly ever (likely = 0) or nearly always (1) taken */
static void tcg_wasm_out_op_if_hint(TCGContext *s, int likely)
{
    bb_hint_next(likely);
    tcg_wasm_out_op_if_noret(s);
}

static void tcg_wasm_out_op_if_ret_i64(TCGContext *s)
{
    tcg_wasm_out8(s, 0x04);
    tcg_wasm_out8(s, 0x7e);
}

static void tcg_wasm_out_op_if_ret_i32(TCGContext *s)
{
    tcg_wasm_out8(s, 0x04);
    tcg_wasm_out8(s, 0x7f);
}

static void tcg_wasm_out_op_else(TCGContext *s)
{
    tcg_wasm_out8(s, 0x05);
}

static void tcg_wasm_out_op_end(TCGContext *s)
{
    tcg_wasm_out8(s, 0x0b);
}

static void tcg_wasm_out_op_i32_eqz(TCGContext *s){ tcg_wasm_out8(s, 0x45); }
static void tcg_wasm_out_op_i32_eq(TCGContext *s){ tcg_wasm_out8(s, 0x46); }
static void tcg_wasm_out_op_i32_and(TCGContext *s){ tcg_wasm_out8(s, 0x71); }
static void tcg_wasm_out_op_i32_or(TCGContext *s){ tcg_wasm_out8(s, 0x72); }
//static void tcg_wasm_out_op_i32_xor(TCGContext *s){ tcg_wasm_out8(s, 0x73); }
static void tcg_wasm_out_op_i32_shl(TCGContext *s){ tcg_wasm_out8(s, 0x74); }
static void tcg_wasm_out_op_i32_shr_s(TCGContext *s){ tcg_wasm_out8(s, 0x75); }
static void tcg_wasm_out_op_i32_shr_u(TCGContext *s){ tcg_wasm_out8(s, 0x76); }
static void tcg_wasm_out_op_i32_rotl(TCGContext *s){ tcg_wasm_out8(s, 0x77); }
static void tcg_wasm_out_op_i32_rotr(TCGContext *s){ tcg_wasm_out8(s, 0x78); }
static void tcg_wasm_out_op_i32_clz(TCGContext *s){ tcg_wasm_out8(s, 0x67); }
static void tcg_wasm_out_op_i32_ctz(TCGContext *s){ tcg_wasm_out8(s, 0x68); }
static void tcg_wasm_out_op_i32_popcnt(TCGContext *s){ tcg_wasm_out8(s, 0x69); }
static void tcg_wasm_out_op_i32_add(TCGContext *s){ tcg_wasm_out8(s, 0x6a); }
//static void tcg_wasm_out_op_i32_sub(TCGContext *s){ tcg_wasm_out8(s, 0x6b); }
//static void tcg_wasm_out_op_i32_mul(TCGContext *s){ tcg_wasm_out8(s, 0x6c); }
//static void tcg_wasm_out_op_i32_div_s(TCGContext *s){ tcg_wasm_out8(s, 0x6d); }
//static void tcg_wasm_out_op_i32_div_u(TCGContext *s){ tcg_wasm_out8(s, 0x6e); }
//static void tcg_wasm_out_op_i32_rem_s(TCGContext *s){ tcg_wasm_out8(s, 0x6f); }
//static void tcg_wasm_out_op_i32_rem_u(TCGContext *s){ tcg_wasm_out8(s, 0x70); }
static void tcg_wasm_out_op_i32_ne(TCGContext *s){ tcg_wasm_out8(s, 0x47); }
//static void tcg_wasm_out_op_i32_le_u(TCGContext *s){ tcg_wasm_out8(s, 0x4d); }

static void tcg_wasm_out_op_i64_eqz(TCGContext *s){ tcg_wasm_out8(s, 0x50); }
static void tcg_wasm_out_op_i64_eq(TCGContext *s){ tcg_wasm_out8(s, 0x51); }
static void tcg_wasm_out_op_i64_and(TCGContext *s){ tcg_wasm_out8(s, 0x83); }
static void tcg_wasm_out_op_i64_or(TCGContext *s){ tcg_wasm_out8(s, 0x84); }
static void tcg_wasm_out_op_i64_xor(TCGContext *s){ tcg_wasm_out8(s, 0x85); }
static void tcg_wasm_out_op_i64_shl(TCGContext *s){ tcg_wasm_out8(s, 0x86); }
static void tcg_wasm_out_op_i64_shr_s(TCGContext *s){ tcg_wasm_out8(s, 0x87); }
static void tcg_wasm_out_op_i64_shr_u(TCGContext *s){ tcg_wasm_out8(s, 0x88); }
static void tcg_wasm_out_op_i64_rotl(TCGContext *s){ tcg_wasm_out8(s, 0x89); }
static void tcg_wasm_out_op_i64_rotr(TCGContext *s){ tcg_wasm_out8(s, 0x8a); }
static void tcg_wasm_out_op_i64_clz(TCGContext *s){ tcg_wasm_out8(s, 0x79); }
static void tcg_wasm_out_op_i64_ctz(TCGContext *s){ tcg_wasm_out8(s, 0x7a); }
static void tcg_wasm_out_op_i64_popcnt(TCGContext *s){ tcg_wasm_out8(s, 0x7b); }
static void tcg_wasm_out_op_i64_add(TCGContext *s){ tcg_wasm_out8(s, 0x7c); }
static void tcg_wasm_out_op_i64_sub(TCGContext *s){ tcg_wasm_out8(s, 0x7d); }
static void tcg_wasm_out_op_i64_mul(TCGContext *s){ tcg_wasm_out8(s, 0x7e); }
static void tcg_wasm_out_op_i64_div_s(TCGContext *s){ tcg_wasm_out8(s, 0x7f); }
static void tcg_wasm_out_op_i64_div_u(TCGContext *s){ tcg_wasm_out8(s, 0x80); }
static void tcg_wasm_out_op_i64_rem_s(TCGContext *s){ tcg_wasm_out8(s, 0x81); }
static void tcg_wasm_out_op_i64_rem_u(TCGContext *s){ tcg_wasm_out8(s, 0x82); }
//static void tcg_wasm_out_op_i64_ne(TCGContext *s){ tcg_wasm_out8(s, 0x52); }
static void tcg_wasm_out_op_i64_le_u(TCGContext *s){ tcg_wasm_out8(s, 0x58); }
static void tcg_wasm_out_op_i64_lt_u(TCGContext *s){ tcg_wasm_out8(s, 0x54); }
static void tcg_wasm_out_op_i64_gt_u(TCGContext *s){ tcg_wasm_out8(s, 0x56); }

static void tcg_wasm_out_op_i32_wrap_i64(TCGContext *s){ tcg_wasm_out8(s, 0xa7); }

static void tcg_wasm_out_op_var(TCGContext *s, uint8_t instr, uint8_t i)
{
    tcg_wasm_out8(s, instr);
    tcg_wasm_out8(s, i);
}

static void tcg_wasm_out_op_local_get(TCGContext *s, uint8_t i)
{
    tcg_wasm_out_op_var(s, 0x20, i);
}

static void tcg_wasm_out_op_local_set(TCGContext *s, uint8_t i)
{
    tcg_wasm_out_op_var(s, 0x21, i);
}

static void tcg_wasm_out_op_local_tee(TCGContext *s, uint8_t i)
{
    tcg_wasm_out_op_var(s, 0x22, i);
}

static void tcg_wasm_out_op_global_get(TCGContext *s, uint8_t i)
{
    tcg_wasm_out_op_var(s, 0x23, i);
}

static void tcg_wasm_out_op_global_set(TCGContext *s, uint8_t i)
{
    if (i == tcg_target_reg_index[TCG_REG_R14]) {
        env_cached = false;
    }
    tcg_wasm_out_op_var(s, 0x24, i);
}

/* "global" in these names is historical: with wasm_reg_locals a register is a local */
static void tcg_wasm_out_op_global_get_r(TCGContext *s, TCGReg r0)
{
    if (wasm_reg_locals) {
        tcg_wasm_out_op_local_get(s, REG_LOCAL_BASE + tcg_target_reg_index[r0]);
    } else {
        tcg_wasm_out_op_global_get(s, tcg_target_reg_index[r0]);
    }
}

/* xmmcache: which float entry (index, value gen) a register's bits were read from; -1 = none */
static __thread int8_t wxc_rs_idx[TCG_TARGET_NB_REGS];
static __thread uint32_t wxc_rs_gen[TCG_TARGET_NB_REGS];

static void tcg_wasm_out_op_global_set_r(TCGContext *s, TCGReg r0)
{
    wxc_rs_idx[r0] = -1;
    if (wasm_reg_locals) {
        regs_written |= 1u << tcg_target_reg_index[r0];
        tcg_wasm_out_op_local_set(s, REG_LOCAL_BASE + tcg_target_reg_index[r0]);
    } else {
        tcg_wasm_out_op_global_set(s, tcg_target_reg_index[r0]);
    }
}

static void tcg_wasm_out_op_global_get_r_i32(TCGContext *s, TCGReg r0)
{
    if (r0 == TCG_REG_R14) {
        if (!env_cached) {
            tcg_wasm_out_op_global_get_r(s, r0);
            tcg_wasm_out_op_i32_wrap_i64(s);
            tcg_wasm_out_op_local_tee(s, TMP32_LOCAL_ENV_IDX);
            env_cached = true;
        } else {
            tcg_wasm_out_op_local_get(s, TMP32_LOCAL_ENV_IDX);
        }
        return;
    }
    tcg_wasm_out_op_global_get_r(s, r0);
    tcg_wasm_out_op_i32_wrap_i64(s);
}

/* block pointer: read/written as a local; the global copy is only the resume point */
static void tcg_wasm_out_bp_get(TCGContext *s)
{
    if (wasm_reg_locals) {
        tcg_wasm_out_op_local_get(s, BP_LOCAL_IDX);
    } else {
        tcg_wasm_out_op_global_get(s, BLOCK_PTR_IDX);
    }
}

static void tcg_wasm_out_bp_set(TCGContext *s)
{
    if (wasm_reg_locals) {
        tcg_wasm_out_op_local_set(s, BP_LOCAL_IDX);
    } else {
        tcg_wasm_out_op_global_set(s, BLOCK_PTR_IDX);
    }
}

/*
 * Before a call that may unwind: every register written so far in this TB goes to its global, so
 * a resume entry can reload it. (Within a TB, values only live in registers along straight-line
 * code, so "written so far in emission order" covers everything live here.)
 */
static void tcg_wasm_out_spill_regs(TCGContext *s)
{
    if (!wasm_reg_locals) {
        return;
    }
    uint32_t m = regs_written & ~((1u << tcg_target_reg_index[TCG_REG_R14]) |
                                  (1u << tcg_target_reg_index[TCG_REG_R15]));
    for (int i = 0; m; i++, m >>= 1) {
        if (m & 1) {
            tcg_wasm_out_op_local_get(s, REG_LOCAL_BASE + i);
            tcg_wasm_out_op_global_set(s, i);
        }
    }
}

static void tcg_wasm_out_op_i32_const(TCGContext *s, int32_t v)
{
    tcg_wasm_out8(s, 0x41);
    tcg_wasm_out_leb128_sint32_t(s, v);
}

static void tcg_wasm_out_op_i64_const(TCGContext *s, int64_t v)
{
    tcg_wasm_out8(s, 0x42);
    tcg_wasm_out_leb128_sint64_t(s, v);
}

static void tcg_wasm_out_op_loadstore(TCGContext *s, uint8_t instr, uint32_t a, uint32_t o)
{
    tcg_wasm_out8(s, instr);
    tcg_wasm_out_leb128_uint32_t(s, a);
    tcg_wasm_out_leb128_uint32_t(s, o);
}

static __thread uint32_t gc_store_at;    /* where the last i64.store or i64.store32 starts */
static void tcg_wasm_out_op_i64_store(TCGContext *s, uint32_t a, uint32_t o)
{
    gc_store_at = cur_sub_buf_off_rel();
    tcg_wasm_out_op_loadstore(s, 0x37, a, o);
}

static void tcg_wasm_out_op_i32_store(TCGContext *s, uint32_t a, uint32_t o)
{
    tcg_wasm_out_op_loadstore(s, 0x36, a, o);
}

static void tcg_wasm_out_op_i64_store8(TCGContext *s, uint32_t a, uint32_t o)
{
    tcg_wasm_out_op_loadstore(s, 0x3c, a, o);
}
    
static void tcg_wasm_out_op_i64_store16(TCGContext *s, uint32_t a, uint32_t o)
{
    tcg_wasm_out_op_loadstore(s, 0x3d, a, o);
}

static void tcg_wasm_out_op_i64_store32(TCGContext *s, uint32_t a, uint32_t o)
{
    gc_store_at = cur_sub_buf_off_rel();
    tcg_wasm_out_op_loadstore(s, 0x3e, a, o);
}

static void tcg_wasm_out_op_i64_load(TCGContext *s, uint32_t a, uint32_t o)
{
    tcg_wasm_out_op_loadstore(s, 0x29, a, o);
}

static void tcg_wasm_out_op_i32_load(TCGContext *s, uint32_t a, uint32_t o)
{
    tcg_wasm_out_op_loadstore(s, 0x28, a, o);
}

 static void tcg_wasm_out_op_i64_load8_s(TCGContext *s, uint32_t a, uint32_t o)
{
    tcg_wasm_out_op_loadstore(s, 0x30, a, o);
}

static void tcg_wasm_out_op_i64_load8_u(TCGContext *s, uint32_t a, uint32_t o)
{
    tcg_wasm_out_op_loadstore(s, 0x31, a, o);
}

static void tcg_wasm_out_op_i64_load16_s(TCGContext *s, uint32_t a, uint32_t o)
{
    tcg_wasm_out_op_loadstore(s, 0x32, a, o);
}

static void tcg_wasm_out_op_i64_load16_u(TCGContext *s, uint32_t a, uint32_t o)
{
    tcg_wasm_out_op_loadstore(s, 0x33, a, o);
}

static void tcg_wasm_out_op_i64_load32_u(TCGContext *s, uint32_t a, uint32_t o)
{
    tcg_wasm_out_op_loadstore(s, 0x35, a, o);
}

static void tcg_wasm_out_op_i64_load32_s(TCGContext *s, uint32_t a, uint32_t o)
{
    tcg_wasm_out_op_loadstore(s, 0x34, a, o);
}

static void tcg_wasm_out_op_return(TCGContext *s)
{
    tcg_wasm_out8(s, 0x0f);
}

/*
 * Bootbox regions (see bb_region_* in tcg.c, /bootbox-tune region=K): a hot TB is compiled into
 * ONE wasm function together with the TBs its direct jumps are linked to, so those hops become
 * branches inside the function instead of calls into another instance. The body of each TB is
 * generated as usual; the places that depend on where it ends up (helper import numbers, the
 * in-region jump) are emitted with fixed-width operands and listed here, and patched when the
 * region is assembled.
 */
#define BB_RPATCH_MAX 512
#define BB_RPATCH_CALL 0      /* off: 2-byte LEB128 helper import index */
#define BB_RPATCH_GOTO 1      /* off: 11-byte condition; off8: 3-byte condition of hop[1] */
#define BB_RPATCH_IND 2       /* inline TB lookup: off: 1-byte enable; off2/off3: 10-byte i64.const pc;
                               * off4: 5-byte jump-cache entry offset; off5: 5-byte TranslationBlock *;
                               * off6: 5-byte predicted code address; off7: 5-byte flags;
                               * off8: 10-byte cs_base (0 = the target has none to compare) */
struct bb_rhop { uint32_t tbptr, doinit, end, sel, br; };
struct bb_rpatch {
    struct bb_rhop hop[2];     /* GOTO: the jump; the way around the reload when no helper ran */
    uint32_t off, off2, off3, off4, off5, off6, off7, off8;
    bool link;                 /* GOTO: decided by the region's `broken` local (onelink) */
    bool stale;                /* GOTO: the cached guest registers are not valid here (gcache) */
    uint32_t tci_off;          /* GOTO from goto_ptr: interpreter-code offset just after the goto_ptr */
    uint16_t val;              /* CALL: helper number; GOTO from goto_ptr: 1 + index of its IND patch */
    uint8_t kind, which;       /* GOTO: 0/1 = the TB's direct jumps, 2 = goto_ptr, 3 = its other targets */
    /* filled in when the region is assembled (goto_ptr sites) */
    uint32_t target, tbs, ent_off, tflags;
    uint64_t pc, tcs;
    uint8_t inl;
};
extern int wasm_region_ind;
static __thread const TCGOp *te_op;   /* the op being emitted */
static void te_reset(void);
static __thread int bb_ind_pending;   /* 1 + index of the IND patch waiting for its goto_ptr */
__thread struct bb_rpatch bb_rpatch[BB_RPATCH_MAX];
__thread int bb_rpatch_n;
__thread bool bb_rpatch_overflow;
extern int wasm_region_k;
/*
 * fasthop (/bootbox-tune fasthop=0 turns it off): a jump between two TBs of a region enters its
 * target behind the target's prologue (env, stack and do_init are already right) and a jump to a
 * member further down is a plain branch to it instead of a trip through the region's br_table.
 * Integer code gains (sysbench +10%), but regions made of float code lose (CPU-Z single-core -9%
 * under WebKit), so bb_region_build does it only where fewer than half of the members use floats.
 */
int bb_fast_hop = 1;

/*
 * onelink (/bootbox-tune onelink=0 turns it off): a direct jump inside a region does not read its live
 * jump slot. One word per region says whether any of those slots was unlinked since the region was
 * assembled; it is read when the region is entered. bb_links_broken (accel/tcg/translate-all.c) sets it
 * and requests an exit from every vCPU, which each TB tests at its start, so a running region leaves at
 * its next hop, as it would find a reset slot. With the word set the hops compare the slots again.
 */
int bb_one_link = 1;

/*
 * gcache (/bootbox-tune gcache=0 turns it off): inside a region that loops, the guest registers (the
 * TCG globals in env) are also kept in wasm locals, so a block reads what the block before it wrote
 * without a load - a counter that lives in memory costs a store-to-load round trip per iteration.
 * Memory is written as before, at the same places: faults, helpers, interrupts and an exit from the
 * region see the same env as without it.
 *   - a load of a whole global from env is recorded; bb_region_build turns it into local.get;
 *   - a store of a whole global is followed by a gap that bb_region_build fills with local.set;
 *   - a helper that may write globals makes the rest of its TB `stale`: loads stay loads. When it really
 *     ran (it may sit on a rare path: a divide's), a hop from there enters its target through the
 *     region's loop top, which reloads the locals. So does every entry from outside.
 *   - the address and mask of the softmmu lookup table are kept the same way. They change only inside
 *     helpers with side effects (a lookup that misses leaves the compiled code with lddeopt=1).
 */
#define GC_MAX 60                    /* the last local, 66 + 60 + 1, still takes one byte */
#define GC_GLOBALS 50                /* of these, for globals; the rest for lookup tables */
#define GC_BIAS 0x10000              /* offsets in bb_gc_off are stored + this (tables lie below env) */
#define GC_SPAN 4096                 /* env bytes covered */
#define GC_PATCH_MAX 1024
struct bb_gcent {
    uint32_t off;
    uint8_t st;                      /* kind 1/2: length of the store instruction that ends at off */
    uint8_t idx, kind, len, reg;     /* kind 0: load (len bytes at off), 1: 64-bit store gap, 2: 32-bit,
                                      * 3: gap where the pass turns dirty, 4: the TB's can_do_io store
                                      * (idx 1: not a plain clear), 5: env must be exact here (gcsink),
                                      * 6: the same on the way of the jump in patch idx + 256 * reg,
                                      * 7: a part of the interrupt test at the TB's start (chkcut; idx 1:
                                      * a helper of this TB has side effects, 2: it may jump to itself) */
};
/*
 * chkcut (/bootbox-tune chkcut=0 turns it off): each TB starts with a test for a pending interrupt (6-7 host
 * instructions). Inside a region one test per way around a loop is enough: bb_region_build blanks it in the
 * members no loop comes back to. Kept behind a TB whose helpers have side effects: one may have invalidated
 * the next TB (self-modifying code), and that test is what leaves the region then.
 */
int bb_chk_cut = 1;
extern __thread bool bb_self_dest;   /* accel/tcg/translator.c */
static __thread uint8_t gc_chk;      /* idx of the kind 7 entries of this TB */
static __thread uint8_t gc_chk_at;   /* 0: the load is still to come, 1: the branch is, 2: both are out */
#define BB_ICOUNT_OFF ((intptr_t)offsetof(CPUNegativeOffsetState, icount_decr.u32) - \
                       (intptr_t)sizeof(CPUNegativeOffsetState))
/*
 * gcsink (/bootbox-tune gcsink=0 turns it off): the members on a loop do not store the registers at all, only
 * into the locals. Every place where something else may look at env - a jump out of the loop, an exit, a
 * lookup that misses, a helper that reads registers - is recorded (kinds 5 and 6) and bb_region_build puts
 * the stores there.
 */
int bb_gc_sink = 1;
static __thread bool gc_unsunk;      /* a register was stored since the last kind 5 on every path to here */
static __thread bool tb_resumes;     /* this TB can be entered in the middle, or jumps back inside itself */
int bb_no_resume_test = 1;           /* /bootbox-tune resumetest=1: test for it in every TB */
int bb_gcache = 1;                   /* 2: only the lookup table, not the registers */
extern int bb_ld_deopt;              /* tcg/wasm32.c: /bootbox-tune lddeopt=1 */
__thread bool bb_gc_region;          /* the TB being generated is for a region */
__thread int bb_regen_max;           /* its instruction limit (translate-all.c) */
__thread struct bb_gcent bb_gcent[GC_PATCH_MAX];
__thread int bb_gcent_n;             /* > GC_PATCH_MAX: too many, no cache in this region */
__thread uint32_t bb_gc_off[GC_MAX]; /* env offset of slot i, + GC_BIAS, bit 31 = 32 bits */
__thread int bb_gc_n;
static __thread uint8_t gc_slot[GC_SPAN / 4];    /* offset / 4 -> 1 + slot (both halves of an i64) */
static __thread bool gc_on, gc_stale, gc_tstale;
static __thread uint8_t gc_tlb[16][2];           /* mmu index, mask / table -> 1 + slot */

static void gc_scan(TCGContext *s)
{
    gc_on = bb_gcache && bb_gc_region && wasm_reg_locals && bb_fast_hop;
    gc_stale = gc_tstale = tb_resumes = false;
    gc_unsunk = true;
    bb_gcent_n = 0;
    if (!gc_on) {
        return;
    }
    if (!bb_gc_n && bb_gcache == 1) {
        TCGTemp *envt = tcgv_ptr_temp(tcg_env);
        for (int i = 0; i < s->nb_globals && bb_gc_n < GC_GLOBALS; i++) {
            TCGTemp *ts = &s->temps[i];
            intptr_t o = ts->mem_offset;
            if (ts->kind != TEMP_GLOBAL || ts->mem_base != envt || o < 0 || o > GC_SPAN - 8 || (o & 3) ||
                (ts->type != TCG_TYPE_I64 && ts->type != TCG_TYPE_I32) || gc_slot[o / 4]) {
                continue;
            }
            bb_gc_off[bb_gc_n++] = (o + GC_BIAS) | (ts->type == TCG_TYPE_I32 ? 0x80000000u : 0);
            gc_slot[o / 4] = bb_gc_n;
            if (ts->type == TCG_TYPE_I64) {
                gc_slot[o / 4 + 1] = bb_gc_n;
            }
        }
    }
    /* a jump back inside the TB could reach a load from behind a helper: stale from the start then */
    bool seen[256] = { false }, back = false, call = false, side = false, inval = false;
    TCGOp *op;
    QTAILQ_FOREACH(op, &s->ops, link) {
        TCGOpcode c = op->opc;
        if (c == INDEX_op_set_label) {
            int id = arg_label(op->args[0])->id;
            if (id < 256) {
                seen[id] = true;
            }
        } else if (c == INDEX_op_br || c == INDEX_op_brcond_i32 || c == INDEX_op_brcond_i64) {
            int id = arg_label(op->args[c == INDEX_op_br ? 0 : 3])->id;
            back |= id >= 256 || seen[id];
        } else if (c == INDEX_op_call) {
            call |= bb_gcache == 1 && !(tcg_call_flags(op) & (TCG_CALL_NO_WRITE_GLOBALS | TCG_CALL_NO_READ_GLOBALS));
            side |= !(tcg_call_flags(op) & TCG_CALL_NO_SIDE_EFFECTS);
            /* one that may not even read the registers cannot touch guest memory either */
            inval |= !(tcg_call_flags(op) & (TCG_CALL_NO_SIDE_EFFECTS | TCG_CALL_NO_READ_GLOBALS));
        }
    }
    gc_chk = (inval || !bb_ld_deopt) | bb_self_dest << 1;
    gc_chk_at = bb_chk_cut ? 0 : 2;
    gc_stale = back && call;
    gc_tstale = back && side;
}

/* slot of the whole global at env + offset (size 4 or 8), -1: none there, -2: part of one */
static int gc_find(intptr_t offset, int size)
{
    if (offset < 0 || offset + size > GC_SPAN) {
        return -1;
    }
    int a = gc_slot[offset / 4], b = gc_slot[(offset + size - 1) / 4];
    if (!a && !b) {
        return -1;
    }
    if (a && a == b) {
        uint32_t o = bb_gc_off[a - 1];
        if ((o & 0x7fffffff) == offset + GC_BIAS && (o >> 31 ? 4 : 8) == size) {
            return a - 1;
        }
    }
    return -2;
}

static struct bb_gcent *gc_new(int idx, int kind)
{
    static __thread struct bb_gcent dummy;
    struct bb_gcent *e = bb_gcent_n < GC_PATCH_MAX ? &bb_gcent[bb_gcent_n] : &dummy;
    bb_gcent_n = MIN(bb_gcent_n + 1, GC_PATCH_MAX + 1);
    e->off = cur_sub_buf_off_rel();
    e->idx = idx;
    e->kind = kind;
    return e;
}

/* something other than the locals reads the registers in env after this point. path: on a side path that
 * leaves the code (what follows here is not reached from it) */
static void gc_exact(bool path)
{
    if (gc_on && gc_unsunk) {
        gc_new(0, 5)->len = 0;
        gc_unsunk = path;
    }
}

/* a load at env + offset that is not served from a local */
static void gc_read(TCGReg base, intptr_t offset, int size)
{
    if (gc_on && base == TCG_AREG0 && gc_find(offset, size) != -1) {
        gc_exact(false);
    }
}

/* the registers in env may have changed behind the locals: the pass is dirty until the next reload */
static void gc_dirty(TCGContext *s)
{
    if (gc_on) {
        gc_new(0, 3)->len = 4;
        for (int n = 0; n < 4; n++) {
            tcg_wasm_out8(s, 0x01);
        }
    }
}

/* a store of `size` bytes at env + offset was just emitted (val = the register, a whole i32/i64) */
static void gc_stored(TCGContext *s, intptr_t offset, int size, TCGReg val)
{
    if (!gc_on) {
        return;
    }
    int i = gc_find(offset, size);
    if (i == -2) {
        gc_stale = true;
        gc_dirty(s);
    } else if (i >= 0) {
        struct bb_gcent *e = gc_new(i, size == 8 ? 1 : 2);
        e->st = MIN(e->off - gc_store_at, 255);
        gc_unsunk = true;
        e->reg = REG_LOCAL_BASE + tcg_target_reg_index[val];
        e->len = size == 8 ? 4 : 6;
        for (int n = 0; n < e->len; n++) {
            tcg_wasm_out8(s, 0x01);
        }
    }
}

static struct bb_rpatch *bb_rpatch_new(int kind)
{
    if (bb_rpatch_n >= BB_RPATCH_MAX) {
        bb_rpatch_overflow = true;
        return &bb_rpatch[BB_RPATCH_MAX - 1];
    }
    struct bb_rpatch *r = &bb_rpatch[bb_rpatch_n++];
    memset(r, 0, sizeof(*r));
    r->kind = kind;
    return r;
}

static void tcg_wasm_out_op_call(TCGContext *s, uint32_t func_idx)
{
    tcg_wasm_out8(s, 0x10);
    if (wasm_region_k && func_idx < 16384) {
        struct bb_rpatch *r = bb_rpatch_new(BB_RPATCH_CALL);
        r->off = cur_sub_buf_off_rel();
        r->val = func_idx;
        tcg_wasm_out8(s, 0x80 | (func_idx & 0x7f));
        tcg_wasm_out8(s, func_idx >> 7);
        return;
    }
    tcg_wasm_out_leb128_uint32_t(s, func_idx);
}

static void tcg_wasm_out_op_i64_extend_i32_u(TCGContext *s)
{
    tcg_wasm_out8(s, 0xad);
}

static void tcg_wasm_out_op_i64_extend_i32_s(TCGContext *s)
{
    tcg_wasm_out8(s, 0xac);
}

static void tcg_wasm_out_op_i64_extend8_s(TCGContext *s)
{
    tcg_wasm_out8(s, 0xc2);
}

static void tcg_wasm_out_op_i64_extend16_s(TCGContext *s)
{
    tcg_wasm_out8(s, 0xc3);
}

/*
 * Bootbox xmmcache (/bootbox-tune xmmcache=0 turns it off).
 *
 * QEMU keeps the guest's vector registers in env, so every SSE instruction re-reads its operands
 * from memory: CPU-Z's benchmark kernel is 80% SSE (74 register-to-register movaps, 52 mulss, ...)
 * and each inlined float op also re-checked MXCSR. Within a translation block this remembers which
 * wasm local holds the current contents of which env bytes, for the range the target registers
 * (wasm32_xc_lo/hi: x86 xmm_regs, xmm_t0, mmx_t0), and serves loads from it.
 *
 * WRITE-THROUGH: every store still goes to env, so env is exact at every instruction - helpers,
 * faults and longjmps, TB exits and the interpreter see no difference; an entry is only a copy
 * and dropping one is always safe. An entry lives from where it is made to the next label
 * (control-flow join), the next call that may write env, or the next store over its bytes; a
 * store through a pointer the backend cannot resolve drops them all. The one block boundary it
 * survives is a guest load/store (the TLB-miss path cannot write the vector registers): a resume
 * entry into that block reloads every live entry from env first (wxc_reload_on_resume).
 * The MXCSR check is cached the same way: its local is 1 = "checked: round-to-nearest, FTZ/DAZ
 * off"; the default 0 takes the exact softfloat path.
 */
enum { WXC_I64, WXC_I32L, WXC_F32, WXC_F64, WXC_V128 };  /* i64 local / low 32 bits of an i64 local / f32 / f64 / v128 */
#define WXC_NI64 6
#define WXC_NF32 8
#define WXC_NF64 4
#define WXC_NV128 6
#define WXC_V0 (WXC_NI64 + WXC_NF32 + WXC_NF64)  /* first v128 entry */
#define WXC_N (WXC_V0 + WXC_NV128)
#define WXC_LOCAL0 41                            /* after the float locals 31..40 (FPL_*) */
#define WXC_GUARD_LOCAL (WXC_LOCAL0 + WXC_V0)    /* then the v128 locals 60..65 */
#define WXC_LOCAL(i) (WXC_LOCAL0 + (i) + ((i) >= WXC_V0))
#define WXC_SCRATCH_V 40                         /* FPL_V128 + 3: only the AVX emitter uses it */
typedef struct { int32_t off; int8_t kind; bool valid; uint32_t gen; } WxcEnt;   /* gen: new for every value put in the local */
static __thread WxcEnt wxc[WXC_N];
static __thread uint8_t wxc_rr[4];
static __thread bool wxc_guard_valid;
static __thread uint32_t wxc_gen, wxc_guard_gen;
__thread bool wasm_xc_locals;                    /* this TB declares the cache locals (tcg.c) */
/* the current call's argument classes: an env offset (>= 0) or one of these */
enum { WXA_UNKNOWN = INT32_MIN, WXA_ENV, WXA_CONST, WXA_NONE };   /* NONE = no such argument */
#define WXC_ARGS 6
static __thread int32_t wxc_arg[WXC_ARGS];
static __thread bool wxc_call_handled;           /* the inline emitter kept the cache exact */

/* the call op being emitted (set by tcg.c tcg_reg_alloc_call) */
#define TCG_WASM_CUR_CALL_OP 1
static __thread TCGOp *wasm_cur_call_op;

static __thread bool wxc_tb;                     /* this TB uses the cache (wasm_xc_scan) */

static inline bool wxc_on(void)
{
    return wxc_tb;
}

/* does this helper become an inline scalar float operation (arithmetic, compare, convert)? */
static bool wxc_scalar_fp(const void *func)
{
    const WasmFpInline *t = wasm32_fp_inline;
    if (!t || !func) {
        return false;
    }
    for (int op = 0; op < WFP_NOPS; op++) {
        if (t->helper[WFP_SS][op] == func || t->helper[WFP_SD][op] == func) {
            return true;
        }
    }
    for (int x = 0; x < WFPX_N; x++) {
        if (t->xhelper[x] == func) {
            return true;
        }
    }
    return false;
}

static inline int wxc_size(int kind)
{
    return kind == WXC_V128 ? 16 : (kind == WXC_I64 || kind == WXC_F64) ? 8 : 4;
}

static void wfp_simd(TCGContext *s, uint32_t op);
static void wxc_reset(void)
{
    for (int i = 0; i < WXC_N; i++) {
        wxc[i].valid = false;
    }
    wxc_guard_valid = false;
}

/* drop every entry overlapping [off, off + size) */
static void wxc_kill(int32_t off, int size)
{
    for (int i = 0; i < WXC_N; i++) {
        if (wxc[i].valid && wxc[i].off < off + size && off < wxc[i].off + wxc_size(wxc[i].kind)) {
            wxc[i].valid = false;
        }
    }
}

static bool wxc_cacheable(int32_t off, int size)
{
    return wxc_on() && off >= wasm32_xc_lo && off + size <= wasm32_xc_hi;
}

/* an entry that starts at off and covers size bytes (the exact size preferred), or -1 */
static int wxc_find(int32_t off, int size)
{
    int best = -1;
    for (int i = 0; i < WXC_N; i++) {
        if (wxc[i].valid && wxc[i].off == off && wxc_size(wxc[i].kind) >= size) {
            if (wxc_size(wxc[i].kind) == size) {
                return i;
            }
            best = i;
        }
    }
    return best;
}

/* the entry of exactly this kind at off, or -1 */
static int wxc_find_kind(int32_t off, int kind)
{
    for (int i = 0; i < WXC_N; i++) {
        if (wxc[i].valid && wxc[i].off == off && wxc[i].kind == kind) {
            return i;
        }
    }
    return -1;
}

/* a slot for a new entry of this kind (a free one, else round robin); not yet marked valid */
static int wxc_alloc(int kind)
{
    int pool = kind == WXC_F32 ? 1 : kind == WXC_F64 ? 2 : kind == WXC_V128 ? 3 : 0;
    int base = pool == 0 ? 0 : pool == 1 ? WXC_NI64 : pool == 2 ? WXC_NI64 + WXC_NF32 : WXC_V0;
    int n = pool == 0 ? WXC_NI64 : pool == 1 ? WXC_NF32 : pool == 2 ? WXC_NF64 : WXC_NV128;
    int idx = -1;
    for (int j = 0; j < n; j++) {
        if (!wxc[base + j].valid) {
            idx = base + j;
            break;
        }
    }
    if (idx < 0) {
        idx = base + wxc_rr[pool];
        wxc_rr[pool] = (wxc_rr[pool] + 1) % n;
    }
    wxc[idx].valid = false;
    wasm_xc_locals = true;
    return idx;
}

static void wxc_set(int idx, int32_t off, int kind)
{
    wxc[idx].off = off;
    wxc[idx].kind = kind;
    wxc[idx].gen = ++wxc_gen;
    wxc[idx].valid = true;
}

/*
 * Pushes entry idx's first bytes as `want`: WXC_I64 (8 bytes), WXC_I32L (4 bytes, zero-extended to
 * i64 like the backend's 32-bit env loads), WXC_F32, WXC_F64. Only reinterprets / wraps: exact bits.
 */
static void wxc_push(TCGContext *s, int idx, int want)
{
    int have = wxc[idx].kind;
    tcg_wasm_out_op_local_get(s, WXC_LOCAL(idx));
    if (have == WXC_V128) {                                     /* lane 0: f32x4 f64x2 i64x2 i32x4.extract_lane */
        wfp_simd(s, want == WXC_F32 ? 0x1f : want == WXC_F64 ? 0x21 : want == WXC_I64 ? 0x1d : 0x1b);
        tcg_wasm_out8(s, 0);
        if (want == WXC_I32L) {
            tcg_wasm_out_op_i64_extend_i32_u(s);
        }
        return;
    }
    if (have == want) {
        if (want == WXC_I32L) {                                 /* upper bits of the local: don't care */
            tcg_wasm_out_op_i32_wrap_i64(s);
            tcg_wasm_out_op_i64_extend_i32_u(s);
        }
        return;
    }
    /* to raw bits: i64 (8-byte kinds) or i32 (4-byte kinds) on the stack */
    bool wide;
    switch (have) {
    case WXC_F64: tcg_wasm_out8(s, 0xbd); wide = true; break;   /* i64.reinterpret_f64 */
    case WXC_F32: tcg_wasm_out8(s, 0xbc); wide = false; break;  /* i32.reinterpret_f32 */
    case WXC_I32L: tcg_wasm_out_op_i32_wrap_i64(s); wide = false; break;
    default: wide = true; break;                                /* WXC_I64 */
    }
    switch (want) {
    case WXC_I64:                                               /* only from an 8-byte kind */
        break;
    case WXC_F64:
        tcg_wasm_out8(s, 0xbf);                                 /* f64.reinterpret_i64 */
        break;
    case WXC_I32L:
        if (wide) {
            tcg_wasm_out_op_i32_wrap_i64(s);
        }
        tcg_wasm_out_op_i64_extend_i32_u(s);
        break;
    case WXC_F32:
        if (wide) {
            tcg_wasm_out_op_i32_wrap_i64(s);
        }
        tcg_wasm_out8(s, 0xbe);                                 /* f32.reinterpret_i32 */
        break;
    }
}

/* env as an i32 address, without touching env_cached (safe inside conditional code) */
static void wxc_env(TCGContext *s)
{
    tcg_wasm_out_op_global_get_r(s, TCG_AREG0);
    tcg_wasm_out_op_i32_wrap_i64(s);
}

/* a SIMD load or store at env + off (its address, and the value of a store, are on the stack) */
static void wxc_simd_mem(TCGContext *s, uint32_t op, int32_t off)
{
    wfp_simd(s, op);
    tcg_wasm_out_leb128_uint32_t(s, 0);
    tcg_wasm_out_leb128_uint32_t(s, (uint32_t)off);
}

/*
 * xmmcache bit 32: whole vector registers in v128 locals. A 16-byte load, a load that clears the rest of the
 * register and a register copy leave one behind, scalar float operations keep it up to date, and copies and
 * 16-byte stores read it. The store to env is then always 16 bytes, which any later load can be served from.
 */
static bool wxc_v128_on(void)
{
    return wxc_on() && (wasm_xmmcache_enabled & 32);
}

/* pushes the 16 bytes at env + off, keeping them as an entry */
static void wxc_push_v128(TCGContext *s, int32_t off)
{
    int e = wxc_v128_on() && wxc_cacheable(off, 16) ? wxc_find_kind(off, WXC_V128) : -1;
    if (e >= 0) {
        tcg_wasm_out_op_local_get(s, WXC_LOCAL(e));
        return;
    }
    if (!wxc_v128_on() || !wxc_cacheable(off, 16)) {
        wxc_env(s);
        wxc_simd_mem(s, 0x00, off);
        return;
    }
    int lo8 = wxc_find(off, 8), lo4 = wxc_find(off, 4), hi8 = wxc_find(off + 8, 8);
    if (lo4 >= 0) {
        /* part of it was stored on its own just now: a load of all of it would wait for that store */
        wxc_push(s, lo8 >= 0 ? lo8 : lo4, lo8 >= 0 ? WXC_F64 : WXC_F32);
        wfp_simd(s, lo8 >= 0 ? 0x14 : 0x13);                    /* f64x2.splat, f32x4.splat */
        tcg_wasm_out_op_local_set(s, WXC_SCRATCH_V);
        if (lo8 < 0) {
            wxc_env(s);
            tcg_wasm_out_op_local_get(s, WXC_SCRATCH_V);
            wxc_simd_mem(s, 0x56, off + 4);                     /* v128.load32_lane 1 */
            tcg_wasm_out8(s, 1);
            tcg_wasm_out_op_local_set(s, WXC_SCRATCH_V);
        }
        if (hi8 >= 0) {
            tcg_wasm_out_op_local_get(s, WXC_SCRATCH_V);
            wxc_push(s, hi8, WXC_I64);
            wfp_simd(s, 0x1e);                                  /* i64x2.replace_lane 1 */
        } else {
            wxc_env(s);
            tcg_wasm_out_op_local_get(s, WXC_SCRATCH_V);
            wxc_simd_mem(s, 0x57, off + 8);                     /* v128.load64_lane 1 */
        }
        tcg_wasm_out8(s, 1);
    } else {
        wxc_env(s);
        wxc_simd_mem(s, 0x00, off);
    }
    e = wxc_alloc(WXC_V128);
    tcg_wasm_out_op_local_tee(s, WXC_LOCAL(e));
    wxc_set(e, off, WXC_V128);
}

/* the value of kind `kind` on the stack goes to lane 0 of the register whose v128 entry was ve, and to env */
static void wxc_commit_lane0(TCGContext *s, int ve, int32_t off, int val_local, bool f64)
{
    tcg_wasm_out_op_local_get(s, WXC_LOCAL(ve));
    tcg_wasm_out_op_local_get(s, val_local);
    wfp_simd(s, f64 ? 0x22 : 0x20);                             /* f64x2 / f32x4.replace_lane 0 */
    tcg_wasm_out8(s, 0);
    tcg_wasm_out_op_local_set(s, WXC_LOCAL(ve));
    wxc_env(s);
    tcg_wasm_out_op_local_get(s, WXC_LOCAL(ve));
    wxc_simd_mem(s, 0x0b, off);
}

/* the load opcode for a kind (i64.load / i64.load32_u / f32.load / f64.load) */
static uint8_t wxc_load_op(int kind)
{
    return kind == WXC_I64 ? 0x29 : kind == WXC_I32L ? 0x35 : kind == WXC_F32 ? 0x2a : 0x2b;
}

/* pushes env[off] as `kind` read from memory, keeping a copy as a new entry when cacheable */
static void wxc_load_mem(TCGContext *s, int32_t off, int kind)
{
    wxc_env(s);
    tcg_wasm_out_op_loadstore(s, wxc_load_op(kind), 0, (uint32_t)off);
    if (wxc_cacheable(off, wxc_size(kind))) {
        int e = wxc_alloc(kind);
        tcg_wasm_out_op_local_tee(s, WXC_LOCAL(e));
        wxc_set(e, off, kind);
    }
}

/*
 * val = env[off] for a TCG load in the cached range. xmmcache bit 8: movaps after a scalar float op reads
 * 8 bytes of which the low 4 were just stored alone - the host cannot forward that store and waits for it
 * to reach the cache - so the 8 bytes are put together from the float's local and the older upper half.
 * The register also remembers the float entry it came from (wxc_store hands the float on).
 */
static void wxc_ld(TCGContext *s, int32_t off, int kind, TCGReg val)
{
    int e = wxc_find_kind(off, kind), half;
    if (e < 0) {
        e = wxc_find(off, wxc_size(kind));
    }
    if (e >= 0) {
        wxc_push(s, e, kind);
    } else if ((wasm_xmmcache_enabled & 8) && kind == WXC_I64 && (half = wxc_find(off, 4)) >= 0) {
        wxc_push(s, half, WXC_I32L);
        wxc_env(s);
        tcg_wasm_out_op_loadstore(s, 0x35, 0, (uint32_t)off + 4);      /* i64.load32_u */
        tcg_wasm_out_op_i64_const(s, 32);
        tcg_wasm_out_op_i64_shl(s);
        tcg_wasm_out_op_i64_or(s);
        e = wxc_alloc(WXC_I64);
        tcg_wasm_out_op_local_tee(s, WXC_LOCAL(e));
        wxc_set(e, off, WXC_I64);
    } else {
        wxc_load_mem(s, off, kind);
    }
    tcg_wasm_out_op_global_set_r(s, val);
    if (wasm_xmmcache_enabled & 8) {
        int f = wxc_find_kind(off, WXC_F32);
        if (f < 0 && kind == WXC_I64) {
            f = wxc_find_kind(off, WXC_F64);
        }
        if (f >= 0) {
            wxc_rs_idx[val] = f;
            wxc_rs_gen[val] = wxc[f].gen;
        }
    }
}

/* pushes i32 != 0 unless MXCSR is round-to-nearest with FTZ and DAZ off (from env itself) */
static void wxc_mxcsr_check(TCGContext *s, const WasmFpInline *t)
{
    int lo = MIN(t->round_off, MIN(t->ftz_off, t->daz_off));
    int hi = MAX(t->round_off, MAX(t->ftz_off, t->daz_off));
    if (hi - lo < 8) {
        uint64_t mask = (0xffull << (8 * (t->round_off - lo))) | (0xffull << (8 * (t->ftz_off - lo))) |
                        (0xffull << (8 * (t->daz_off - lo)));
        wxc_env(s);
        tcg_wasm_out_op_i64_load(s, 0, lo);
        tcg_wasm_out_op_i64_const(s, (int64_t)mask);
        tcg_wasm_out_op_i64_and(s);
        tcg_wasm_out_op_i64_eqz(s);
        tcg_wasm_out_op_i32_eqz(s);
    } else {
        wxc_env(s);
        tcg_wasm_out_op_loadstore(s, 0x2d, 0, t->round_off);   /* i32.load8_u */
        wxc_env(s);
        tcg_wasm_out_op_loadstore(s, 0x2d, 0, t->ftz_off);
        tcg_wasm_out_op_i32_or(s);
        wxc_env(s);
        tcg_wasm_out_op_loadstore(s, 0x2d, 0, t->daz_off);
        tcg_wasm_out_op_i32_or(s);
    }
}

/* pushes i32 1 when the float op must take its slow path for MXCSR; checked once per region */
static void wxc_guard(TCGContext *s, const WasmFpInline *t)
{
    wasm_xc_locals = true;
    int lo = MIN(t->round_off, MIN(t->ftz_off, t->daz_off));
    int hi = MAX(t->round_off, MAX(t->ftz_off, t->daz_off));
    if (!wxc_guard_valid && (wasm_xmmcache_enabled & 64) && hi - lo < 8) {
        /*
         * As a number, not as a comparison: WebKit does a comparison again wherever its result is tested,
         * here with a 64-bit constant - five instructions for every float operation. The bytes are 0..3.
         */
        uint64_t mask = (0xffull << (8 * (t->round_off - lo))) | (0xffull << (8 * (t->ftz_off - lo))) |
                        (0xffull << (8 * (t->daz_off - lo)));
        wxc_env(s);
        tcg_wasm_out_op_i64_load(s, 0, lo);
        tcg_wasm_out_op_i64_const(s, (int64_t)mask);
        tcg_wasm_out_op_i64_and(s);
        tcg_wasm_out_op_local_tee(s, TMP64_4_IDX);
        tcg_wasm_out_op_local_get(s, TMP64_4_IDX);
        tcg_wasm_out_op_i64_const(s, 32);
        tcg_wasm_out_op_i64_shr_u(s);
        tcg_wasm_out_op_i64_or(s);
        tcg_wasm_out_op_i32_wrap_i64(s);
        tcg_wasm_out_op_i32_const(s, 1);
        tcg_wasm_out8(s, 0x6b);                                 /* i32.sub */
        tcg_wasm_out_op_i32_const(s, 31);
        tcg_wasm_out8(s, 0x76);                                 /* i32.shr_u: 1 = ok */
        tcg_wasm_out_op_local_set(s, WXC_GUARD_LOCAL);
        wxc_guard_valid = true;
        wxc_guard_gen = ++wxc_gen;
    } else if (!wxc_guard_valid) {
        wxc_mxcsr_check(s, t);
        tcg_wasm_out_op_i32_eqz(s);
        tcg_wasm_out_op_local_set(s, WXC_GUARD_LOCAL);          /* 1 = ok */
        wxc_guard_valid = true;
        wxc_guard_gen = ++wxc_gen;
    }
    tcg_wasm_out_op_local_get(s, WXC_GUARD_LOCAL);
    tcg_wasm_out_op_i32_eqz(s);
}

/*
 * Forward labels (xmmcache bit 2). The x86 frontend keeps short forward jumps inside a TB (hammock=1:
 * comiss; jbe +4; addss), so most labels of SSE code join two known paths. Each branch to a label
 * records the cache as it is there; at the label an entry stays when every recorded path and the
 * fall-through hold the same value (the same gen) in the same local. The pre-pass counted the branches
 * to each label: one not seen yet at the label is a backward one, and nothing is kept.
 */
#define WXC_LABELS 64
typedef struct { uint16_t branches, seen; bool guard; uint32_t guard_gen; bool valid[WXC_N]; uint32_t gen[WXC_N]; } WxcLabel;
static __thread WxcLabel wxc_label[WXC_LABELS];

static void wxc_at_branch(int id)
{
    if (id >= WXC_LABELS || !wxc_on()) {
        return;
    }
    WxcLabel *l = &wxc_label[id];
    bool first = l->seen++ == 0;
    for (int i = 0; i < WXC_N; i++) {
        l->valid[i] = wxc[i].valid && (first || (l->valid[i] && l->gen[i] == wxc[i].gen));
        l->gen[i] = wxc[i].gen;
    }
    l->guard = wxc_guard_valid && (first || (l->guard && l->guard_gen == wxc_guard_gen));
    l->guard_gen = wxc_guard_gen;
}

static void wxc_at_label(int id)
{
    WxcLabel *l = id < WXC_LABELS ? &wxc_label[id] : NULL;
    if (!l || !wxc_on() || !(wasm_xmmcache_enabled & 2) || l->seen != l->branches) {
        wxc_reset();
        return;
    }
    if (!l->seen) {
        return;                                                 /* only the fall-through gets here */
    }
    for (int i = 0; i < WXC_N; i++) {
        wxc[i].valid = wxc[i].valid && l->valid[i] && l->gen[i] == wxc[i].gen;
    }
    wxc_guard_valid = wxc_guard_valid && l->guard && l->guard_gen == wxc_guard_gen;
}

/*
 * At the start of the block that follows a guest load/store: if this is where a resumed TB
 * re-enters (BP == block_idx), its locals are fresh - reload the live entries from env.
 */
static void wxc_reload_on_resume(TCGContext *s, int block_idx)
{
    bool any = wxc_guard_valid;
    for (int i = 0; i < WXC_N; i++) {
        any |= wxc[i].valid;
    }
    if (!any || !wxc_on()) {
        return;
    }
    tcg_wasm_out_bp_get(s);
    tcg_wasm_out_op_i64_const(s, block_idx);
    tcg_wasm_out_op_i64_eq(s);
    tcg_wasm_out_op_if_noret(s);
    for (int i = 0; i < WXC_N; i++) {
        if (wxc[i].valid) {
            wxc_env(s);
            if (wxc[i].kind == WXC_V128) {
                wxc_simd_mem(s, 0x00, wxc[i].off);
            } else {
                tcg_wasm_out_op_loadstore(s, wxc_load_op(wxc[i].kind), 0, (uint32_t)wxc[i].off);
            }
            tcg_wasm_out_op_local_set(s, WXC_LOCAL(i));
        }
    }
    if (wxc_guard_valid && wasm32_fp_inline) {
        wxc_mxcsr_check(s, wasm32_fp_inline);
        tcg_wasm_out_op_i32_eqz(s);
        tcg_wasm_out_op_local_set(s, WXC_GUARD_LOCAL);
    } else {
        wxc_guard_valid = false;
    }
    tcg_wasm_out_op_end(s);
}

/*
 * Translation-time pre-pass (tcg.c, before register allocation): for every call op, the class of
 * each input argument - env itself, a constant, env + a constant offset (the x86 frontend computes
 * its vector-register pointers as tcg_gen_addi_ptr(ptr, tcg_env, offset) right before the helper
 * call), or unknown. Values are tracked per temp in op order and forgotten at every label.
 */
#define WXC_CALLS_MAX 2048
static __thread TCGOp *wxc_call_op[WXC_CALLS_MAX];
static __thread int32_t wxc_call_arg[WXC_CALLS_MAX][WXC_ARGS];
static __thread int wxc_ncalls, wxc_call_cur;

static void wasm_xc_scan(TCGContext *s)
{
    wxc_ncalls = 0;
    wxc_call_cur = 0;
    wxc_tb = (wasm_xmmcache_enabled & 1) && wasm_reg_locals && wasm32_xc_hi > wasm32_xc_lo;
    if (!wxc_tb) {
        return;
    }
    if (wasm_xmmcache_enabled & 16) {
        /* only blocks with two or more scalar float operations have anything to reuse */
        TCGOp *o;
        int n = 0;
        QTAILQ_FOREACH(o, &s->ops, link) {
            if (o->opc == INDEX_op_call && wxc_scalar_fp(tcg_call_func(o)) && ++n == 2) {
                break;
            }
        }
        if (n < 2) {
            wxc_tb = false;
            return;
        }
    }
    memset(wxc_label, 0, sizeof(wxc_label));
    int nt = s->nb_temps;
    int32_t *toff = tcg_malloc(sizeof(int32_t) * nt);
    TCGTemp *envt = tcgv_ptr_temp(tcg_env);
    TCGOp *op;

    for (int i = 0; i < nt; i++) {
        toff[i] = WXA_UNKNOWN;
    }
#define WXC_TIDX(ts) ((int)((ts) - s->temps))
#define WXC_CLASS(ts) ((ts) == envt ? WXA_ENV : (ts)->kind == TEMP_CONST ? WXA_CONST : toff[WXC_TIDX(ts)])
    QTAILQ_FOREACH(op, &s->ops, link) {
        TCGOpcode c = op->opc;
        if (c == INDEX_op_set_label) {
            for (int i = 0; i < nt; i++) {
                toff[i] = WXA_UNKNOWN;
            }
            continue;
        }
        if (c == INDEX_op_br || c == INDEX_op_brcond_i32 || c == INDEX_op_brcond_i64) {
            TCGLabel *l = arg_label(op->args[c == INDEX_op_br ? 0 : 3]);
            if (l->id < WXC_LABELS) {
                wxc_label[l->id].branches++;
            }
            continue;
        }
        if (c == INDEX_op_call) {
            int nb_o = TCGOP_CALLO(op), nb_i = TCGOP_CALLI(op);
            if (wxc_ncalls < WXC_CALLS_MAX) {
                wxc_call_op[wxc_ncalls] = op;
                for (int j = 0; j < WXC_ARGS; j++) {
                    wxc_call_arg[wxc_ncalls][j] =
                        j < nb_i ? WXC_CLASS(arg_temp(op->args[nb_o + j])) : WXA_NONE;
                }
                wxc_ncalls++;
            }
            for (int j = 0; j < nb_o; j++) {
                toff[WXC_TIDX(arg_temp(op->args[j]))] = WXA_UNKNOWN;
            }
            continue;
        }
        if (c == INDEX_op_add_i32 || c == INDEX_op_add_i64) {
            TCGTemp *d = arg_temp(op->args[0]), *a = arg_temp(op->args[1]), *b = arg_temp(op->args[2]);
            int32_t v = WXA_UNKNOWN;
            if (a == envt && b->kind == TEMP_CONST && b->val >= 0 && b->val < 0x40000000) {
                v = (int32_t)b->val;
            } else if (b == envt && a->kind == TEMP_CONST && a->val >= 0 && a->val < 0x40000000) {
                v = (int32_t)a->val;
            }
            toff[WXC_TIDX(d)] = v;
            continue;
        }
        if (c == INDEX_op_mov_i32 || c == INDEX_op_mov_i64) {
            TCGTemp *d = arg_temp(op->args[0]), *a = arg_temp(op->args[1]);
            int32_t v = WXC_CLASS(a);
            toff[WXC_TIDX(d)] = v >= 0 ? v : WXA_UNKNOWN;
            continue;
        }
        for (int j = 0; j < tcg_op_defs[c].nb_oargs; j++) {
            toff[WXC_TIDX(arg_temp(op->args[j]))] = WXA_UNKNOWN;
        }
    }
#undef WXC_CLASS
#undef WXC_TIDX
}

/* fill wxc_arg[] for the call being emitted (wasm_cur_call_op) */
static void wxc_call_args(void)
{
    for (int j = 0; j < WXC_ARGS; j++) {
        wxc_arg[j] = WXA_UNKNOWN;
    }
    for (int k = wxc_call_cur; k < wxc_ncalls; k++) {
        if (wxc_call_op[k] == wasm_cur_call_op) {
            memcpy(wxc_arg, wxc_call_arg[k], sizeof(wxc_arg));
            wxc_call_cur = k + 1;
            return;
        }
    }
}

/* the env offset of helper argument n, or -1 */
static int32_t wxc_argoff(int n)
{
    return (n < WXC_ARGS && wxc_arg[n] >= 0) ? wxc_arg[n] : -1;
}

/*
 * A TCG store of `size` bytes from register val to base + offset. Keeps the cache exact; returns true
 * when it emitted the (write-through) store itself.
 */
static bool wxc_store(TCGContext *s, int size, TCGReg val, TCGReg base, intptr_t offset)
{
    if (base != TCG_AREG0) {
        if (base != TCG_REG_CALL_STACK) {
            wxc_reset();                     /* a computed pointer may point into env */
        }
        return false;
    }
    wxc_kill(offset, size);
    if ((size != 4 && size != 8) || !wxc_cacheable(offset, size)) {
        return false;
    }
    int kind = size == 4 ? WXC_I32L : WXC_I64;
    int e = wxc_alloc(kind);
    tcg_wasm_out_op_global_get_r_i32(s, base);
    tcg_wasm_out_op_global_get_r(s, val);
    tcg_wasm_out_op_local_tee(s, WXC_LOCAL(e));
    if (size == 4) {
        tcg_wasm_out_op_i64_store32(s, 0, (uint32_t)offset);
    } else {
        tcg_wasm_out_op_i64_store(s, 0, (uint32_t)offset);
    }
    wxc_set(e, offset, kind);
    int f = wxc_rs_idx[val];
    if (f >= 0 && wxc[f].valid && wxc[f].gen == wxc_rs_gen[val] && wxc_size(wxc[f].kind) <= size) {
        /* the bytes just copied are a float that is in a local: the copy gets one too */
        int fk = wxc[f].kind;
        tcg_wasm_out_op_local_get(s, WXC_LOCAL(f));
        int n = wxc_alloc(fk);
        tcg_wasm_out_op_local_set(s, WXC_LOCAL(n));
        wxc_set(n, offset, fk);
    }
    return true;
}

/* after an inline helper whose emitter did not track the cache: it can only write through its
 * pointer arguments (16..64 bytes each); an argument that may be an unresolved pointer drops all */
static void wxc_after_generic_inline(void)
{
    for (int j = 0; j < WXC_ARGS; j++) {
        if (wxc_arg[j] >= 0) {
            wxc_kill(wxc_arg[j], 64);
        } else if (wxc_arg[j] == WXA_UNKNOWN) {
            wxc_reset();
            return;
        }
    }
}

static void tcg_wasm_out_op_not(TCGContext *s){
    tcg_wasm_out_op_i64_const(s, -1);
    tcg_wasm_out_op_i64_xor(s);
}

static void tcg_wasm_out_op_set_r_as_i64(TCGContext *s, TCGReg al, TCGReg ah)
{
    tcg_wasm_out_op_local_set(s, TMP64_4_IDX);

    // set lower bits
    tcg_wasm_out_op_local_get(s, TMP64_4_IDX);
    tcg_wasm_out_op_i64_const(s, 0xffffffff);
    tcg_wasm_out_op_i64_and(s);
    tcg_wasm_out_op_global_set_r(s, al);

    // set higher bits
    tcg_wasm_out_op_local_get(s, TMP64_4_IDX);
    tcg_wasm_out_op_i64_const(s, 32);
    tcg_wasm_out_op_i64_shr_u(s);
    tcg_wasm_out_op_i64_const(s, 0xffffffff);
    tcg_wasm_out_op_i64_and(s);
    tcg_wasm_out_op_global_set_r(s, ah);
}

static const struct {
    uint8_t i32;
    uint8_t i64;
} tcg_cond_to_inst[] = {
    [TCG_COND_EQ] =  { 0x46 /* i32.eq */   , 0x51 /* i64.eq */},
    [TCG_COND_NE] =  { 0x47 /* i32.ne */   , 0x52 /* i64.ne */},
    [TCG_COND_LT] =  { 0x48 /* i32.lt_s */ , 0x53 /* i64.lt_s */},
    [TCG_COND_GE] =  { 0x4e /* i32.ge_s */ , 0x59 /* i64.ge_s */},
    [TCG_COND_LE] =  { 0x4c /* i32.le_s */ , 0x57 /* i64.le_s */},
    [TCG_COND_GT] =  { 0x4a /* i32.gt_s */ , 0x55 /* i64.gt_s */},
    [TCG_COND_LTU] = { 0x49 /* i32.lt_u */ , 0x54 /* i64.lt_u */},
    [TCG_COND_GEU] = { 0x4f /* i32.ge_u */ , 0x5a /* i64.ge_u */},
    [TCG_COND_LEU] = { 0x4d /* i32.le_u */ , 0x58 /* i64.le_u */},
    [TCG_COND_GTU] = { 0x4b /* i32.gt_u */ , 0x56 /* i64.gt_u */}
};

static void tcg_wasm_out_op_cond_i64(TCGContext *s, TCGCond cond, TCGReg arg1, TCGReg arg2)
{
    uint8_t op = tcg_cond_to_inst[cond].i64;
    tcg_wasm_out_op_global_get_r(s, arg1);
    tcg_wasm_out_op_global_get_r(s, arg2);
    tcg_wasm_out8(s, op);
}

static void tcg_wasm_out_op_cond_i32(TCGContext *s, TCGCond cond, TCGReg arg1, TCGReg arg2)
{
    uint8_t op = tcg_cond_to_inst[cond].i32;
    tcg_wasm_out_op_global_get_r(s, arg1);
    tcg_wasm_out_op_i32_wrap_i64(s);
    tcg_wasm_out_op_global_get_r(s, arg2);
    tcg_wasm_out_op_i32_wrap_i64(s);
    tcg_wasm_out8(s, op);
}

#define tcg_wasm_out_i64_calc(op)                                            \
    static void tcg_wasm_out_i64_calc_##op(TCGContext *s, TCGReg ret, TCGReg arg1, TCGReg arg2){ \
        tcg_wasm_out_op_global_get_r(s, arg1);                               \
        tcg_wasm_out_op_global_get_r(s, arg2);                               \
        tcg_wasm_out_op_i64_##op(s);                                         \
        tcg_wasm_out_op_global_set_r(s, ret);                                \
    }
tcg_wasm_out_i64_calc(and);
tcg_wasm_out_i64_calc(or);
tcg_wasm_out_i64_calc(xor);
tcg_wasm_out_i64_calc(shl);
tcg_wasm_out_i64_calc(shr_s);
tcg_wasm_out_i64_calc(shr_u);
tcg_wasm_out_i64_calc(rotl);
tcg_wasm_out_i64_calc(rotr);
tcg_wasm_out_i64_calc(add);
tcg_wasm_out_i64_calc(sub);
tcg_wasm_out_i64_calc(mul);
tcg_wasm_out_i64_calc(div_s);
tcg_wasm_out_i64_calc(div_u);
tcg_wasm_out_i64_calc(rem_s);
tcg_wasm_out_i64_calc(rem_u);

static void tcg_wasm_out_rem_s(TCGContext *s, TCGType type, TCGReg ret, TCGReg arg1, TCGReg arg2) {
    switch (type) {
    case TCG_TYPE_I32:
        tcg_wasm_out_op_global_get_r(s, arg1);
        tcg_wasm_out_op_i32_wrap_i64(s);
        tcg_wasm_out_op_i64_extend_i32_s(s);
        tcg_wasm_out_op_global_get_r(s, arg2);
        tcg_wasm_out_op_i32_wrap_i64(s);
        tcg_wasm_out_op_i64_extend_i32_s(s);
        tcg_wasm_out_op_i64_rem_s(s);
        tcg_wasm_out_op_global_set_r(s, ret);
        break;
    case TCG_TYPE_I64:
        tcg_wasm_out_op_global_get_r(s, arg1);
        tcg_wasm_out_op_global_get_r(s, arg2);
        tcg_wasm_out_op_i64_rem_s(s);
        tcg_wasm_out_op_global_set_r(s, ret);
        break;
    default:
        g_assert_not_reached();
    }
}

static void tcg_wasm_out_rem_u(TCGContext *s, TCGType type, TCGReg ret, TCGReg arg1, TCGReg arg2) {
    switch (type) {
    case TCG_TYPE_I32:
        tcg_wasm_out_op_global_get_r(s, arg1);
        tcg_wasm_out_op_i64_const(s, 0xffffffff);
        tcg_wasm_out_op_i64_and(s);
        tcg_wasm_out_op_global_get_r(s, arg2);
        tcg_wasm_out_op_i64_const(s, 0xffffffff);
        tcg_wasm_out_op_i64_and(s);
        tcg_wasm_out_op_i64_rem_u(s);
        tcg_wasm_out_op_global_set_r(s, ret);
        break;
    case TCG_TYPE_I64:
        tcg_wasm_out_op_global_get_r(s, arg1);
        tcg_wasm_out_op_global_get_r(s, arg2);
        tcg_wasm_out_op_i64_rem_u(s);
        tcg_wasm_out_op_global_set_r(s, ret);
        break;
    default:
        g_assert_not_reached();
    }
}

static void tcg_wasm_out_div_s(TCGContext *s, TCGType type, TCGReg ret, TCGReg arg1, TCGReg arg2) {
    switch (type) {
    case TCG_TYPE_I32:
        tcg_wasm_out_op_global_get_r(s, arg1);
        tcg_wasm_out_op_i32_wrap_i64(s);
        tcg_wasm_out_op_i64_extend_i32_s(s);
        tcg_wasm_out_op_global_get_r(s, arg2);
        tcg_wasm_out_op_i32_wrap_i64(s);
        tcg_wasm_out_op_i64_extend_i32_s(s);
        tcg_wasm_out_op_i64_div_s(s);
        tcg_wasm_out_op_global_set_r(s, ret);
        break;
    case TCG_TYPE_I64:
        tcg_wasm_out_op_global_get_r(s, arg1);
        tcg_wasm_out_op_global_get_r(s, arg2);
        tcg_wasm_out_op_i64_div_s(s);
        tcg_wasm_out_op_global_set_r(s, ret);
        break;
    default:
        g_assert_not_reached();
    }
}

static void tcg_wasm_out_div_u(TCGContext *s, TCGType type, TCGReg ret, TCGReg arg1, TCGReg arg2) {
    switch (type) {
    case TCG_TYPE_I32:
        tcg_wasm_out_op_global_get_r(s, arg1);
        tcg_wasm_out_op_i64_const(s, 0xffffffff);
        tcg_wasm_out_op_i64_and(s);
        tcg_wasm_out_op_global_get_r(s, arg2);
        tcg_wasm_out_op_i64_const(s, 0xffffffff);
        tcg_wasm_out_op_i64_and(s);
        tcg_wasm_out_op_i64_div_u(s);
        tcg_wasm_out_op_global_set_r(s, ret);
        break;
    case TCG_TYPE_I64:
        tcg_wasm_out_op_global_get_r(s, arg1);
        tcg_wasm_out_op_global_get_r(s, arg2);
        tcg_wasm_out_op_i64_div_u(s);
        tcg_wasm_out_op_global_set_r(s, ret);
        break;
    default:
        g_assert_not_reached();
    }
}

static void tcg_wasm_out_shl(TCGContext *s, TCGType type, TCGReg ret, TCGReg arg1, TCGReg arg2){
    switch (type) {
    case TCG_TYPE_I32:
        tcg_wasm_out_op_global_get_r(s, arg1);
        tcg_wasm_out_op_i64_const(s, 0xffffffff);
        tcg_wasm_out_op_i64_and(s);
        tcg_wasm_out_op_global_get_r(s, arg2);
        tcg_wasm_out_op_i64_const(s, 31);
        tcg_wasm_out_op_i64_and(s);
        tcg_wasm_out_op_i64_shl(s);
        tcg_wasm_out_op_global_set_r(s, ret);
        break;
    case TCG_TYPE_I64:
        tcg_wasm_out_op_global_get_r(s, arg1);
        tcg_wasm_out_op_global_get_r(s, arg2);
        tcg_wasm_out_op_i64_shl(s);
        tcg_wasm_out_op_global_set_r(s, ret);
        break;
    default:
        g_assert_not_reached();
    }
}

static void tcg_wasm_out_shr_u(TCGContext *s, TCGType type, TCGReg ret, TCGReg arg1, TCGReg arg2){
    switch (type) {
    case TCG_TYPE_I32:
        tcg_wasm_out_op_global_get_r(s, arg1);
        tcg_wasm_out_op_i64_const(s, 0xffffffff);
        tcg_wasm_out_op_i64_and(s);
        tcg_wasm_out_op_global_get_r(s, arg2);
        tcg_wasm_out_op_i64_const(s, 31);
        tcg_wasm_out_op_i64_and(s);
        tcg_wasm_out_op_i64_shr_u(s);
        tcg_wasm_out_op_global_set_r(s, ret);
        break;
    case TCG_TYPE_I64:
        tcg_wasm_out_op_global_get_r(s, arg1);
        tcg_wasm_out_op_global_get_r(s, arg2);
        tcg_wasm_out_op_i64_shr_u(s);
        tcg_wasm_out_op_global_set_r(s, ret);
        break;
    default:
        g_assert_not_reached();
    }
}

static void tcg_wasm_out_shr_s(TCGContext *s, TCGType type, TCGReg ret, TCGReg arg1, TCGReg arg2){
    switch (type) {
    case TCG_TYPE_I32:
        tcg_wasm_out_op_global_get_r(s, arg1);
        tcg_wasm_out_op_i32_wrap_i64(s);
        tcg_wasm_out_op_i64_extend_i32_s(s);
        tcg_wasm_out_op_global_get_r(s, arg2);
        tcg_wasm_out_op_i64_const(s, 31);
        tcg_wasm_out_op_i64_and(s);
        tcg_wasm_out_op_i64_shr_s(s);
        tcg_wasm_out_op_global_set_r(s, ret);
        break;
    case TCG_TYPE_I64:
        tcg_wasm_out_op_global_get_r(s, arg1);
        tcg_wasm_out_op_global_get_r(s, arg2);
        tcg_wasm_out_op_i64_shr_s(s);
        tcg_wasm_out_op_global_set_r(s, ret);
        break;
    default:
        g_assert_not_reached();
    }
}
static void tcg_wasm_out_i32_rotl(TCGContext *s, TCGReg ret, TCGReg arg1, TCGReg arg2){
    tcg_wasm_out_op_global_get_r(s, arg1);
    tcg_wasm_out_op_i32_wrap_i64(s);
    tcg_wasm_out_op_global_get_r(s, arg2);
    tcg_wasm_out_op_i32_wrap_i64(s);
    tcg_wasm_out_op_i32_rotl(s);
    tcg_wasm_out_op_i64_extend_i32_s(s);
    tcg_wasm_out_op_global_set_r(s, ret); 
}

static void tcg_wasm_out_i32_rotr(TCGContext *s, TCGReg ret, TCGReg arg1, TCGReg arg2){
    tcg_wasm_out_op_global_get_r(s, arg1);
    tcg_wasm_out_op_i32_wrap_i64(s);
    tcg_wasm_out_op_global_get_r(s, arg2);
    tcg_wasm_out_op_i32_wrap_i64(s);
    tcg_wasm_out_op_i32_rotr(s);
    tcg_wasm_out_op_i64_extend_i32_s(s);
    tcg_wasm_out_op_global_set_r(s, ret); 
}

static void tcg_wasm_out_clz64(TCGContext *s, TCGReg ret, TCGReg arg1, TCGReg arg2){
    tcg_wasm_out_op_global_get_r(s, arg1);
    tcg_wasm_out_op_i64_eqz(s);
    tcg_wasm_out_op_if_ret_i64(s);
    tcg_wasm_out_op_global_get_r(s, arg2);
    tcg_wasm_out_op_else(s);
    tcg_wasm_out_op_global_get_r(s, arg1);
    tcg_wasm_out_op_i64_clz(s);
    tcg_wasm_out_op_end(s);
    tcg_wasm_out_op_global_set_r(s, ret);
}

static void tcg_wasm_out_clz32(TCGContext *s, TCGReg ret, TCGReg arg1, TCGReg arg2){
    tcg_wasm_out_op_global_get_r(s, arg1);
    tcg_wasm_out_op_i64_eqz(s);
    tcg_wasm_out_op_if_ret_i32(s);
    tcg_wasm_out_op_global_get_r(s, arg2);
    tcg_wasm_out_op_i32_wrap_i64(s);
    tcg_wasm_out_op_else(s);
    tcg_wasm_out_op_global_get_r(s, arg1);
    tcg_wasm_out_op_i32_wrap_i64(s);
    tcg_wasm_out_op_i32_clz(s);
    tcg_wasm_out_op_end(s);
    tcg_wasm_out_op_i64_extend_i32_s(s);
    tcg_wasm_out_op_global_set_r(s, ret);
}

static void tcg_wasm_out_ctz64(TCGContext *s, TCGReg ret, TCGReg arg1, TCGReg arg2){
    tcg_wasm_out_op_global_get_r(s, arg1);
    tcg_wasm_out_op_i64_eqz(s);
    tcg_wasm_out_op_if_ret_i64(s);
    tcg_wasm_out_op_global_get_r(s, arg2);
    tcg_wasm_out_op_else(s);
    tcg_wasm_out_op_global_get_r(s, arg1);
    tcg_wasm_out_op_i64_ctz(s);
    tcg_wasm_out_op_end(s);
    tcg_wasm_out_op_global_set_r(s, ret);
}

static void tcg_wasm_out_ctz32(TCGContext *s, TCGReg ret, TCGReg arg1, TCGReg arg2){
    tcg_wasm_out_op_global_get_r(s, arg1);
    tcg_wasm_out_op_i64_eqz(s);
    tcg_wasm_out_op_if_ret_i32(s);
    tcg_wasm_out_op_global_get_r(s, arg2);
    tcg_wasm_out_op_i32_wrap_i64(s);
    tcg_wasm_out_op_else(s);
    tcg_wasm_out_op_global_get_r(s, arg1);
    tcg_wasm_out_op_i32_wrap_i64(s);
    tcg_wasm_out_op_i32_ctz(s);
    tcg_wasm_out_op_end(s);
    tcg_wasm_out_op_i64_extend_i32_s(s);
    tcg_wasm_out_op_global_set_r(s, ret);
}

static void tcg_wasm_out_not(TCGContext *s, TCGReg ret, TCGReg arg){
    tcg_wasm_out_op_global_get_r(s, arg);
    tcg_wasm_out_op_not(s);
    tcg_wasm_out_op_global_set_r(s, ret);
}

static void tcg_wasm_out_andc(TCGContext *s, TCGReg ret, TCGReg arg1, TCGReg arg2){
    tcg_wasm_out_op_global_get_r(s, arg1);
    tcg_wasm_out_op_global_get_r(s, arg2);
    tcg_wasm_out_op_not(s);
    tcg_wasm_out_op_i64_and(s);
    tcg_wasm_out_op_global_set_r(s, ret);
}

static void tcg_wasm_out_orc(TCGContext *s, TCGReg ret, TCGReg arg1, TCGReg arg2){
    tcg_wasm_out_op_global_get_r(s, arg1);
    tcg_wasm_out_op_global_get_r(s, arg2);
    tcg_wasm_out_op_not(s);
    tcg_wasm_out_op_i64_or(s);
    tcg_wasm_out_op_global_set_r(s, ret);
}

static void tcg_wasm_out_eqv(TCGContext *s, TCGReg ret, TCGReg arg1, TCGReg arg2){
    tcg_wasm_out_op_global_get_r(s, arg1);
    tcg_wasm_out_op_global_get_r(s, arg2);
    tcg_wasm_out_op_i64_xor(s);
    tcg_wasm_out_op_not(s);
    tcg_wasm_out_op_global_set_r(s, ret);
}

static void tcg_wasm_out_nand(TCGContext *s, TCGReg ret, TCGReg arg1, TCGReg arg2){
    tcg_wasm_out_op_global_get_r(s, arg1);
    tcg_wasm_out_op_global_get_r(s, arg2);
    tcg_wasm_out_op_i64_and(s);
    tcg_wasm_out_op_not(s);
    tcg_wasm_out_op_global_set_r(s, ret);
}

static void tcg_wasm_out_nor(TCGContext *s, TCGReg ret, TCGReg arg1, TCGReg arg2){
    tcg_wasm_out_op_global_get_r(s, arg1);
    tcg_wasm_out_op_global_get_r(s, arg2);
    tcg_wasm_out_op_i64_or(s);
    tcg_wasm_out_op_not(s);
    tcg_wasm_out_op_global_set_r(s, ret);
}

static void tcg_wasm_out_neg(TCGContext *s, TCGReg ret, TCGReg arg){
    tcg_wasm_out_op_global_get_r(s, arg);
    tcg_wasm_out_op_not(s);
    tcg_wasm_out_op_i64_const(s, 1);
    tcg_wasm_out_op_i64_add(s);
    tcg_wasm_out_op_global_set_r(s, ret);
}

static struct bb_gcent *gc_load(TCGReg base, intptr_t offset, int size)
{
    if (!gc_on || gc_stale || base != TCG_AREG0) {
        return NULL;
    }
    int i = gc_find(offset, size);
    return i >= 0 ? gc_new(i, 0) : NULL;
}

static void tcg_wasm_out_ld(TCGContext *s, TCGType type, TCGReg val, TCGReg base,
                       intptr_t offset)
{
    struct bb_gcent *gc;
    if (base == TCG_AREG0 && wxc_on()) {                         /* xmmcache: served from a local */
        int kind = type == TCG_TYPE_I32 ? WXC_I32L : WXC_I64;
        if (wxc_cacheable(offset, wxc_size(kind))) {
            wxc_ld(s, offset, kind, val);
            return;
        }
    }
    if (gc_on && (gc_stale || gc_find(offset, type == TCG_TYPE_I32 ? 4 : 8) == -2)) {
        gc_read(base, offset, type == TCG_TYPE_I32 ? 4 : 8);
    }
    switch (type) {
    case TCG_TYPE_I32:
        tcg_wasm_out_op_global_get_r_i32(s, base);
        if ((int32_t)offset < 0) {
            tcg_wasm_out_op_i32_const(s, (int32_t)offset);
            tcg_wasm_out_op_i32_add(s);
            offset = 0;
            base = TCG_REG_CALL_STACK;
        }
        gc = gc_load(base, offset, 4);
        tcg_wasm_out_op_i64_load32_u(s, 0, (uint32_t)offset);
        if (gc) {
            gc->len = cur_sub_buf_off_rel() - gc->off;
        }
        tcg_wasm_out_op_global_set_r(s, val);
        break;
    case TCG_TYPE_I64:
        tcg_wasm_out_op_global_get_r_i32(s, base);
        if ((int32_t)offset < 0) {
            tcg_wasm_out_op_i32_const(s, (int32_t)offset);
            tcg_wasm_out_op_i32_add(s);
            offset = 0;
            base = TCG_REG_CALL_STACK;
        }
        gc = gc_load(base, offset, 8);
        tcg_wasm_out_op_i64_load(s, 0, (uint32_t)offset);
        if (gc) {
            gc->len = cur_sub_buf_off_rel() - gc->off;
        }
        tcg_wasm_out_op_global_set_r(s, val);
        break;
    default:
        g_assert_not_reached();
    }
}

static void tcg_wasm_out_ld8s(TCGContext *s, TCGType type, TCGReg val, TCGReg base,
                       intptr_t offset)
{
    switch (type) {
    case TCG_TYPE_I32:
    case TCG_TYPE_I64:
        tcg_wasm_out_op_global_get_r_i32(s, base);
        if ((int32_t)offset < 0) {
            tcg_wasm_out_op_i32_const(s, (int32_t)offset);
            tcg_wasm_out_op_i32_add(s);
            offset = 0;
        }
        tcg_wasm_out_op_i64_load8_s(s, 0, (uint32_t)offset);
        tcg_wasm_out_op_global_set_r(s, val);
        break;
    default:
        g_assert_not_reached();
    }
}

static void tcg_wasm_out_ld8u(TCGContext *s, TCGType type, TCGReg val, TCGReg base,
                       intptr_t offset)
{
    switch (type) {
    case TCG_TYPE_I32:
    case TCG_TYPE_I64:
        tcg_wasm_out_op_global_get_r_i32(s, base);
        if ((int32_t)offset < 0) {
            tcg_wasm_out_op_i32_const(s, (int32_t)offset);
            tcg_wasm_out_op_i32_add(s);
            offset = 0;
        }
        tcg_wasm_out_op_i64_load8_u(s, 0, (uint32_t)offset);
        tcg_wasm_out_op_global_set_r(s, val);
        break;
    default:
        g_assert_not_reached();
    }
}

static void tcg_wasm_out_ld16s(TCGContext *s, TCGType type, TCGReg val, TCGReg base,
                       intptr_t offset)
{
    switch (type) {
    case TCG_TYPE_I32:
    case TCG_TYPE_I64:
        tcg_wasm_out_op_global_get_r_i32(s, base);
        if ((int32_t)offset < 0) {
            tcg_wasm_out_op_i32_const(s, (int32_t)offset);
            tcg_wasm_out_op_i32_add(s);
            offset = 0;
        }
        tcg_wasm_out_op_i64_load16_s(s, 0, (uint32_t)offset);
        tcg_wasm_out_op_global_set_r(s, val);
        break;
    default:
        g_assert_not_reached();
    }
}

static void tcg_wasm_out_ld16u(TCGContext *s, TCGType type, TCGReg val, TCGReg base,
                       intptr_t offset)
{
    switch (type) {
    case TCG_TYPE_I32:
    case TCG_TYPE_I64:
        tcg_wasm_out_op_global_get_r_i32(s, base);
        if ((int32_t)offset < 0) {
            tcg_wasm_out_op_i32_const(s, (int32_t)offset);
            tcg_wasm_out_op_i32_add(s);
            offset = 0;
        }
        tcg_wasm_out_op_i64_load16_u(s, 0, (uint32_t)offset);
        tcg_wasm_out_op_global_set_r(s, val);
        break;
    default:
        g_assert_not_reached();
    }
}

static void tcg_wasm_out_ld32s(TCGContext *s, TCGType type, TCGReg val, TCGReg base,
                       intptr_t offset)
{
    switch (type) {
    case TCG_TYPE_I32:
    case TCG_TYPE_I64:
        tcg_wasm_out_op_global_get_r_i32(s, base);
        if ((int32_t)offset < 0) {
            tcg_wasm_out_op_i32_const(s, (int32_t)offset);
            tcg_wasm_out_op_i32_add(s);
            offset = 0;
        }
        tcg_wasm_out_op_i64_load32_s(s, 0, (uint32_t)offset);
        tcg_wasm_out_op_global_set_r(s, val);
        break;
    default:
        g_assert_not_reached();
    }
}

static void tcg_wasm_out_ld32u(TCGContext *s, TCGType type, TCGReg val, TCGReg base,
                       intptr_t offset)
{
    if (base == TCG_AREG0 && wxc_on()) {                         /* xmmcache: served from a local */
        int kind = WXC_I32L;
        if (wxc_cacheable(offset, wxc_size(kind))) {
            wxc_ld(s, offset, kind, val);
            return;
        }
    }
    switch (type) {
    case TCG_TYPE_I32:
    case TCG_TYPE_I64:
        tcg_wasm_out_op_global_get_r_i32(s, base);
        if ((int32_t)offset < 0) {
            tcg_wasm_out_op_i32_const(s, (int32_t)offset);
            tcg_wasm_out_op_i32_add(s);
            offset = 0;
        }
        tcg_wasm_out_op_i64_load32_u(s, 0, (uint32_t)offset);
        tcg_wasm_out_op_global_set_r(s, val);
        break;
    default:
        g_assert_not_reached();
    }
}

static void tcg_wasm_out_st(TCGContext *s, TCGType type, TCGReg val, TCGReg base,
                       intptr_t offset)
{
    if (wxc_on() && wxc_store(s, (type == TCG_TYPE_I32 ? 4 : 8), val, base, offset)) {        /* xmmcache: write-through */
        return;
    }
    switch (type) {
    case TCG_TYPE_I32:
        tcg_wasm_out_op_global_get_r_i32(s, base);
        if ((int32_t)offset < 0) {
            tcg_wasm_out_op_i32_const(s, (int32_t)offset);
            tcg_wasm_out_op_i32_add(s);
            offset = 0;
        }
        tcg_wasm_out_op_global_get_r(s, val);
        tcg_wasm_out_op_i64_store32(s, 0, (uint32_t)offset);
        break;
    case TCG_TYPE_I64:
        tcg_wasm_out_op_global_get_r_i32(s, base);
        if ((int32_t)offset < 0) {
            tcg_wasm_out_op_i32_const(s, (int32_t)offset);
            tcg_wasm_out_op_i32_add(s);
            offset = 0;
        }
        tcg_wasm_out_op_global_get_r(s, val);
        tcg_wasm_out_op_i64_store(s, 0, (uint32_t)offset);
        break;
    default:
        g_assert_not_reached();
    }
}

static void tcg_wasm_out_st8(TCGContext *s, TCGType type, TCGReg val, TCGReg base,
                       intptr_t offset)
{
    if (wxc_on() && wxc_store(s, 1, val, base, offset)) {        /* xmmcache: write-through */
        return;
    }
    switch (type) {
    case TCG_TYPE_I32:
    case TCG_TYPE_I64:
        tcg_wasm_out_op_global_get_r_i32(s, base);
        if ((int32_t)offset < 0) {
            tcg_wasm_out_op_i32_const(s, (int32_t)offset);
            tcg_wasm_out_op_i32_add(s);
            offset = 0;
        }
        tcg_wasm_out_op_global_get_r(s, val);
        tcg_wasm_out_op_i64_store8(s, 0, (uint32_t)offset);
        break;
    default:
        g_assert_not_reached();
    }
}

static void tcg_wasm_out_st16(TCGContext *s, TCGType type, TCGReg val, TCGReg base,
                       intptr_t offset)
{
    if (wxc_on() && wxc_store(s, 2, val, base, offset)) {        /* xmmcache: write-through */
        return;
    }
    switch (type) {
    case TCG_TYPE_I32:
    case TCG_TYPE_I64:
        tcg_wasm_out_op_global_get_r_i32(s, base);
        if ((int32_t)offset < 0) {
            tcg_wasm_out_op_i32_const(s, (int32_t)offset);
            tcg_wasm_out_op_i32_add(s);
            offset = 0;
        }
        tcg_wasm_out_op_global_get_r(s, val);
        tcg_wasm_out_op_i64_store16(s, 0, (uint32_t)offset);
        break;
    default:
        g_assert_not_reached();
    }
}

static void tcg_wasm_out_st32(TCGContext *s, TCGType type, TCGReg val, TCGReg base,
                       intptr_t offset)
{
    if (wxc_on() && wxc_store(s, 4, val, base, offset)) {        /* xmmcache: write-through */
        return;
    }
    switch (type) {
    case TCG_TYPE_I32:
    case TCG_TYPE_I64:
        tcg_wasm_out_op_global_get_r_i32(s, base);
        if ((int32_t)offset < 0) {
            tcg_wasm_out_op_i32_const(s, (int32_t)offset);
            tcg_wasm_out_op_i32_add(s);
            offset = 0;
        }
        tcg_wasm_out_op_global_get_r(s, val);
        tcg_wasm_out_op_i64_store32(s, 0, (uint32_t)offset);
        break;
    default:
        g_assert_not_reached();
    }
}

static inline bool tcg_wasm_out_sti(TCGContext *s, TCGType type, TCGArg val,
                               TCGReg base, intptr_t offset)
{
    return false;
}

static bool tcg_wasm_out_mov(TCGContext *s, TCGType type, TCGReg ret, TCGReg arg)
{
   switch (type) {
   case TCG_TYPE_I32:
       tcg_wasm_out_op_global_get_r(s, arg);
       tcg_wasm_out_op_i32_wrap_i64(s);
       tcg_wasm_out_op_i64_extend_i32_u(s);
       tcg_wasm_out_op_global_set_r(s, ret);
       break;
   case TCG_TYPE_I64:
       tcg_wasm_out_op_global_get_r(s, arg);
       tcg_wasm_out_op_global_set_r(s, ret);
       break;
   default:
       g_assert_not_reached();
   }
    return true;
}

static void tcg_wasm_out_movi(TCGContext *s, TCGType type,
                        TCGReg ret, tcg_target_long arg)
{
   switch (type) {
   case TCG_TYPE_I32:
       tcg_wasm_out_op_i64_const(s, (int32_t)arg);
       break;
   case TCG_TYPE_I64:
       tcg_wasm_out_op_i64_const(s, arg);
       break;
   default:
       g_assert_not_reached();
   }
   tcg_wasm_out_op_global_set_r(s, ret);
}

static void tcg_wasm_out_ext8s(TCGContext *s, TCGType type, TCGReg rd, TCGReg rs)
{
    switch (type) {
    case TCG_TYPE_I32:
    case TCG_TYPE_I64:
        tcg_wasm_out_op_global_get_r(s, rs);
        tcg_wasm_out_op_i64_extend8_s(s);
        tcg_wasm_out_op_global_set_r(s, rd);
        break;
    default:
        g_assert_not_reached();
    }
}

static void tcg_wasm_out_ext8u(TCGContext *s, TCGReg rd, TCGReg rs)
{
    tcg_wasm_out_op_global_get_r(s, rs);
    tcg_wasm_out_op_i64_const(s, 0xff);
    tcg_wasm_out_op_i64_and(s);
    tcg_wasm_out_op_global_set_r(s, rd);
}

static void tcg_wasm_out_ext16s(TCGContext *s, TCGType type, TCGReg rd, TCGReg rs)
{
    switch (type) {
    case TCG_TYPE_I32:
    case TCG_TYPE_I64:
        tcg_wasm_out_op_global_get_r(s, rs);
        tcg_wasm_out_op_i64_extend16_s(s);
        tcg_wasm_out_op_global_set_r(s, rd);
        break;
    default:
        g_assert_not_reached();
    }
}

static void tcg_wasm_out_ext16u(TCGContext *s, TCGReg rd, TCGReg rs)
{
    tcg_wasm_out_op_global_get_r(s, rs);
    tcg_wasm_out_op_i64_const(s, 0xffff);
    tcg_wasm_out_op_i64_and(s);
    tcg_wasm_out_op_global_set_r(s, rd);
}

static void tcg_wasm_out_ext32s(TCGContext *s, TCGReg rd, TCGReg rs)
{
    tcg_wasm_out_op_global_get_r(s, rs);
    tcg_wasm_out_op_i32_wrap_i64(s);
    tcg_wasm_out_op_i64_extend_i32_s(s);
    tcg_wasm_out_op_global_set_r(s, rd);
}

static void tcg_wasm_out_ext32u(TCGContext *s, TCGReg rd, TCGReg rs)
{
    tcg_wasm_out_op_global_get_r(s, rs);
    tcg_wasm_out_op_i64_const(s, 0xffffffff);
    tcg_wasm_out_op_i64_and(s);
    tcg_wasm_out_op_global_set_r(s, rd);
}

static void tcg_wasm_out_exts_i32_i64(TCGContext *s, TCGReg rd, TCGReg rs)
{
    tcg_wasm_out_ext32s(s, rd, rs);
}

static void tcg_wasm_out_extu_i32_i64(TCGContext *s, TCGReg rd, TCGReg rs)
{
    tcg_wasm_out_ext32u(s, rd, rs);
}

static void tcg_wasm_out_extrl_i64_i32(TCGContext *s, TCGReg rd, TCGReg rs)
{
    tcg_wasm_out_op_global_get_r(s, rs);
    tcg_wasm_out_op_i64_const(s, 0xffffffff);
    tcg_wasm_out_op_i64_and(s);
    tcg_wasm_out_op_global_set_r(s, rd);
}

static void tcg_wasm_out_extrh_i64_i32(TCGContext *s, TCGReg rd, TCGReg rs)
{
    tcg_wasm_out_op_global_get_r(s, rs);
    tcg_wasm_out_op_i64_const(s, 32);
    tcg_wasm_out_op_i64_shr_u(s);
    tcg_wasm_out_op_global_set_r(s, rd);
}

static void tcg_wasm_out_setcond_i32(TCGContext *s, TCGCond cond, TCGReg ret,
                            TCGReg arg1, TCGReg arg2)
{
    tcg_wasm_out_op_cond_i32(s, cond, arg1, arg2);
    tcg_wasm_out_op_i64_extend_i32_u(s);
    tcg_wasm_out_op_global_set_r(s, ret);
}

static void tcg_wasm_out_setcond_i64(TCGContext *s, TCGCond cond, TCGReg ret,
                            TCGReg arg1, TCGReg arg2)
{
    tcg_wasm_out_op_cond_i64(s, cond, arg1, arg2);
    tcg_wasm_out_op_i64_extend_i32_u(s);
    tcg_wasm_out_op_global_set_r(s, ret);
}

static void tcg_wasm_out_movcond_i32(TCGContext *s, TCGCond cond, TCGReg ret,
                            TCGReg c1, TCGReg c2, TCGReg v1, TCGReg v2)
{
    tcg_wasm_out_op_cond_i32(s, cond, c1, c2);
    tcg_wasm_out_op_if_ret_i64(s);
    tcg_wasm_out_op_global_get_r(s, v1);
    tcg_wasm_out_op_else(s);
    tcg_wasm_out_op_global_get_r(s, v2);
    tcg_wasm_out_op_end(s);
    tcg_wasm_out_op_global_set_r(s, ret);
}

static void tcg_wasm_out_movcond_i64(TCGContext *s, TCGCond cond, TCGReg ret,
                            TCGReg c1, TCGReg c2, TCGReg v1, TCGReg v2)
{
    tcg_wasm_out_op_cond_i64(s, cond, c1, c2);
    tcg_wasm_out_op_if_ret_i64(s);
    tcg_wasm_out_op_global_get_r(s, v1);
    tcg_wasm_out_op_else(s);
    tcg_wasm_out_op_global_get_r(s, v2);
    tcg_wasm_out_op_end(s);
    tcg_wasm_out_op_global_set_r(s, ret);
}

static void tcg_wasm_out_add2(TCGContext *s, TCGReg retl, TCGReg reth,
                             TCGReg al, TCGReg ah, TCGReg bl, TCGReg bh)
{
    // add higer
    tcg_wasm_out_op_global_get_r(s, ah);
    tcg_wasm_out_op_global_get_r(s, bh);
    tcg_wasm_out_op_i64_add(s);

    // add lower
    tcg_wasm_out_op_global_get_r(s, al);
    tcg_wasm_out_op_global_get_r(s, bl);
    tcg_wasm_out_op_i64_add(s);

    // get carry
    if ((al == retl) && (bl == retl)) {
        tcg_wasm_out_op_local_set(s, TMP64_0_IDX);
        tcg_wasm_out_op_local_get(s, TMP64_0_IDX);
        tcg_wasm_out_op_global_get_r(s, al);
        tcg_wasm_out_op_i64_lt_u(s);
        tcg_wasm_out_op_i64_extend_i32_s(s);
        tcg_wasm_out_op_local_get(s, TMP64_0_IDX);
        tcg_wasm_out_op_global_set_r(s, retl);
    } else {
        tcg_wasm_out_op_global_set_r(s, retl);
        tcg_wasm_out_op_global_get_r(s, retl);
        if (al == retl) {
            tcg_wasm_out_op_global_get_r(s, bl);
        } else {
            tcg_wasm_out_op_global_get_r(s, al);
        }
        tcg_wasm_out_op_i64_lt_u(s);
        tcg_wasm_out_op_i64_extend_i32_s(s);
    }

    // add carry to higher
    tcg_wasm_out_op_i64_add(s);
    tcg_wasm_out_op_global_set_r(s, reth);
}

static void tcg_wasm_out_sub2(TCGContext *s, TCGReg retl, TCGReg reth,
                             TCGReg al, TCGReg ah, TCGReg bl, TCGReg bh)
{
    // sub higher
    tcg_wasm_out_op_global_get_r(s, ah);
    tcg_wasm_out_op_global_get_r(s, bh);
    tcg_wasm_out_op_i64_sub(s);

    // sub lower
    tcg_wasm_out_op_global_get_r(s, al);
    tcg_wasm_out_op_global_get_r(s, bl);
    tcg_wasm_out_op_i64_sub(s);

    // get underflow
    if (al == retl) {
        tcg_wasm_out_op_local_set(s, TMP64_0_IDX);

        tcg_wasm_out_op_local_get(s, TMP64_0_IDX);
        tcg_wasm_out_op_global_get_r(s, al);
        tcg_wasm_out_op_i64_gt_u(s);

        tcg_wasm_out_op_local_get(s, TMP64_0_IDX);
        tcg_wasm_out_op_global_set_r(s, retl);
    } else {
        tcg_wasm_out_op_global_set_r(s, retl);

        tcg_wasm_out_op_global_get_r(s, retl);
        tcg_wasm_out_op_global_get_r(s, al);
        tcg_wasm_out_op_i64_gt_u(s);
    }

    tcg_wasm_out_op_i64_sub(s);
    tcg_wasm_out_op_global_set_r(s, reth);
}

/*
 * The 32-bit inputs live in 64-bit locals whose upper halves are not defined (a truncation is a
 * plain copy, a constant is sign-extended): extend them here, or the high word of the product is wrong.
 */
static void tcg_wasm_out_mulu2_i32(TCGContext *s, TCGReg retl, TCGReg reth, TCGReg arg1, TCGReg arg2)
{
    tcg_wasm_out_op_global_get_r(s, arg1);
    tcg_wasm_out_op_i32_wrap_i64(s);
    tcg_wasm_out_op_i64_extend_i32_u(s);
    tcg_wasm_out_op_global_get_r(s, arg2);
    tcg_wasm_out_op_i32_wrap_i64(s);
    tcg_wasm_out_op_i64_extend_i32_u(s);
    tcg_wasm_out_op_i64_mul(s);
    tcg_wasm_out_op_set_r_as_i64(s, retl, reth);
}

static void tcg_wasm_out_muls2_i32(TCGContext *s, TCGReg retl, TCGReg reth, TCGReg arg1, TCGReg arg2)
{
    tcg_wasm_out_op_global_get_r(s, arg1);
    tcg_wasm_out_op_i32_wrap_i64(s);
    tcg_wasm_out_op_i64_extend_i32_s(s);
    tcg_wasm_out_op_global_get_r(s, arg2);
    tcg_wasm_out_op_i32_wrap_i64(s);
    tcg_wasm_out_op_i64_extend_i32_s(s);
    tcg_wasm_out_op_i64_mul(s);
    tcg_wasm_out_op_set_r_as_i64(s, retl, reth);
}

static void tcg_wasm_out_muluh_i32(TCGContext *s, TCGReg ret, TCGReg arg1, TCGReg arg2)
{
    tcg_wasm_out_op_global_get_r(s, arg1);
    tcg_wasm_out_op_global_get_r(s, arg2);
    tcg_wasm_out_op_i64_mul(s);
    tcg_wasm_out_op_i64_const(s, 32);
    tcg_wasm_out_op_i64_shr_u(s);
    tcg_wasm_out_op_i32_wrap_i64(s);
    tcg_wasm_out_op_global_set_r(s, ret);
}

static void tcg_wasm_out_mulsh_i32(TCGContext *s, TCGReg ret, TCGReg arg1, TCGReg arg2)
{
    tcg_wasm_out_op_global_get_r(s, arg1);
    tcg_wasm_out_op_global_get_r(s, arg2);
    tcg_wasm_out_op_i64_mul(s);
    tcg_wasm_out_op_i64_const(s, 32);
    tcg_wasm_out_op_i64_shr_u(s);
    tcg_wasm_out_op_i32_wrap_i64(s);
    tcg_wasm_out_op_global_set_r(s, ret);
}

static void tcg_wasm_out_ctpop_i32(TCGContext *s, TCGReg dest, TCGReg src)
{
    tcg_wasm_out_op_global_get_r(s, src);
    tcg_wasm_out_op_i32_wrap_i64(s);
    tcg_wasm_out_op_i32_popcnt(s);
    tcg_wasm_out_op_global_set_r(s, dest);
}

static void tcg_wasm_out_ctpop_i64(TCGContext *s, TCGReg dest, TCGReg src)
{
    tcg_wasm_out_op_global_get_r(s, src);
    tcg_wasm_out_op_i64_popcnt(s);
    tcg_wasm_out_op_global_set_r(s, dest);
}

static void tcg_wasm_out_deposit_i32(TCGContext *s, TCGReg dest, TCGReg arg1, TCGReg arg2, int pos, int len)
{
    int32_t mask = ((1<<len)-1)<<pos;
    tcg_wasm_out_op_global_get_r(s, arg1);
    tcg_wasm_out_op_i32_wrap_i64(s);
    tcg_wasm_out_op_i32_const(s, ~mask);
    tcg_wasm_out_op_i32_and(s);

    tcg_wasm_out_op_global_get_r(s, arg2);
    tcg_wasm_out_op_i32_wrap_i64(s);
    tcg_wasm_out_op_i32_const(s, pos);
    tcg_wasm_out_op_i32_shl(s);
    tcg_wasm_out_op_i32_const(s, mask);
    tcg_wasm_out_op_i32_and(s);

    tcg_wasm_out_op_i32_or(s);

    tcg_wasm_out_op_i64_extend_i32_u(s);
    tcg_wasm_out_op_global_set_r(s, dest);
}

static void tcg_wasm_out_deposit_i64(TCGContext *s, TCGReg dest, TCGReg arg1, TCGReg arg2, int pos, int len)
{
    int64_t mask = (((int64_t)1<<len)-1)<<pos;
    tcg_wasm_out_op_global_get_r(s, arg1);
    tcg_wasm_out_op_i64_const(s, ~mask);
    tcg_wasm_out_op_i64_and(s);

    tcg_wasm_out_op_global_get_r(s, arg2);
    tcg_wasm_out_op_i64_const(s, pos);
    tcg_wasm_out_op_i64_shl(s);
    tcg_wasm_out_op_i64_const(s, mask);
    tcg_wasm_out_op_i64_and(s);

    tcg_wasm_out_op_i64_or(s);
    
    tcg_wasm_out_op_global_set_r(s, dest);
}

static void tcg_wasm_out_extract(TCGContext *s, TCGReg dest, TCGReg arg1, int pos, int len, TCGType type, bool sign)
{
    /*
     * The registers are i64 for both types, so move the field to the top of the
     * 64-bit value and shift it back down: exact for i32 too (pos + len <= 32),
     * zero/sign-extended like TCI's extract32/sextract32. (The i32 case used
     * "32 - len", which kept the bits above the field: extract(x, 30, 1) could
     * be 2 or 3 -> AArch64 SRSHR/URSHR .4s and every other i32 extract wrong.)
     */
    int rs = 64 - len;
    (void)type;
    int sl = rs - pos;
    tcg_wasm_out_op_global_get_r(s, arg1);
    if (sl > 0) {
        tcg_wasm_out_op_i64_const(s, sl);
        tcg_wasm_out_op_i64_shl(s);
    }
    tcg_wasm_out_op_i64_const(s, rs);
    if (sign) {
        tcg_wasm_out_op_i64_shr_s(s);
    } else {
        tcg_wasm_out_op_i64_shr_u(s);
    }
    tcg_wasm_out_op_global_set_r(s, dest);
}

static void tcg_wasm_out_extract2_i32(TCGContext *s, TCGReg dest, TCGReg arg1, TCGReg arg2, int pos)
{
    tcg_wasm_out_op_global_get_r(s, arg2);
    tcg_wasm_out_op_i64_const(s, 32-pos);
    tcg_wasm_out_op_i64_shl(s);

    tcg_wasm_out_op_global_get_r(s, arg1);
    tcg_wasm_out_op_i64_const(s, 0xffffffff);
    tcg_wasm_out_op_i64_and(s);
    tcg_wasm_out_op_i64_const(s, pos);
    tcg_wasm_out_op_i64_shr_u(s);

    tcg_wasm_out_op_i64_or(s);

    tcg_wasm_out_op_i64_const(s, 0xffffffff);
    tcg_wasm_out_op_i64_and(s);
    tcg_wasm_out_op_global_set_r(s, dest);
}

static void tcg_wasm_out_extract2_i64(TCGContext *s, TCGReg dest, TCGReg arg1, TCGReg arg2, int pos)
{
    tcg_wasm_out_op_global_get_r(s, arg2);
    tcg_wasm_out_op_i64_const(s, 64-pos);
    tcg_wasm_out_op_i64_shl(s);
        
    tcg_wasm_out_op_global_get_r(s, arg1);
    tcg_wasm_out_op_i64_const(s, pos);
    tcg_wasm_out_op_i64_shr_u(s);

    tcg_wasm_out_op_i64_or(s);
    tcg_wasm_out_op_global_set_r(s, dest);
}

static void tcg_wasm_out_bswap64(TCGContext *s, TCGReg dest, TCGReg src, int flags)
{
    tcg_wasm_out_op_global_get_r(s, src); // ABCDEFGH
    tcg_wasm_out_op_i64_const(s, 32);
    tcg_wasm_out_op_i64_rotr(s);
    tcg_wasm_out_op_local_set(s, TMP64_0_IDX); // EFGHABCD

    tcg_wasm_out_op_local_get(s, TMP64_0_IDX);
    tcg_wasm_out_op_i64_const(s, 0xff000000ff000000);
    tcg_wasm_out_op_i64_and(s);
    tcg_wasm_out_op_i64_const(s, 24);
    tcg_wasm_out_op_i64_shr_u(s); // ___E___A

    tcg_wasm_out_op_local_get(s, TMP64_0_IDX);
    tcg_wasm_out_op_i64_const(s, 0x00ff000000ff0000);
    tcg_wasm_out_op_i64_and(s);
    tcg_wasm_out_op_i64_const(s, 8);
    tcg_wasm_out_op_i64_shr_u(s); // __F___B_

    tcg_wasm_out_op_i64_or(s);

    tcg_wasm_out_op_local_get(s, TMP64_0_IDX);
    tcg_wasm_out_op_i64_const(s, 0x0000ff000000ff00);
    tcg_wasm_out_op_i64_and(s);
    tcg_wasm_out_op_i64_const(s, 8);
    tcg_wasm_out_op_i64_shl(s); // _G___C__

    tcg_wasm_out_op_local_get(s, TMP64_0_IDX);
    tcg_wasm_out_op_i64_const(s, 0x000000ff000000ff);
    tcg_wasm_out_op_i64_and(s);
    tcg_wasm_out_op_i64_const(s, 24);
    tcg_wasm_out_op_i64_shl(s); // H___D___
    
    tcg_wasm_out_op_i64_or(s);

    tcg_wasm_out_op_i64_or(s); // HGFEDCBA
    tcg_wasm_out_op_global_set_r(s, dest);
}

static void tcg_wasm_out_bswap32(TCGContext *s, TCGReg dest, TCGReg src, int flags)
{
    tcg_wasm_out_op_global_get_r(s, src);
    tcg_wasm_out_op_i32_wrap_i64(s);
    tcg_wasm_out_op_local_set(s, TMP32_LOCAL_0_IDX);
    
    tcg_wasm_out_op_local_get(s, TMP32_LOCAL_0_IDX); // ABCD
    tcg_wasm_out_op_i32_const(s, 16);
    tcg_wasm_out_op_i32_rotr(s);
    tcg_wasm_out_op_local_set(s, TMP32_LOCAL_0_IDX); // CDAB

    tcg_wasm_out_op_local_get(s, TMP32_LOCAL_0_IDX);
    tcg_wasm_out_op_i32_const(s, 0xff00ff00);
    tcg_wasm_out_op_i32_and(s);
    tcg_wasm_out_op_i32_const(s, 8);
    tcg_wasm_out_op_i32_shr_u(s); // _C_A

    tcg_wasm_out_op_local_get(s, TMP32_LOCAL_0_IDX);
    tcg_wasm_out_op_i32_const(s, 0x00ff00ff);
    tcg_wasm_out_op_i32_and(s);
    tcg_wasm_out_op_i32_const(s, 8);
    tcg_wasm_out_op_i32_shl(s); // D_B_

    tcg_wasm_out_op_i32_or(s); // DCBA
    tcg_wasm_out_op_i64_extend_i32_u(s);
    tcg_wasm_out_op_global_set_r(s, dest);
}

static void tcg_wasm_out_bswap16(TCGContext *s, TCGReg dest, TCGReg src, int flags)
{
    tcg_wasm_out_op_global_get_r(s, src);
    tcg_wasm_out_op_i32_wrap_i64(s);
    tcg_wasm_out_op_local_set(s, TMP32_LOCAL_0_IDX);

    tcg_wasm_out_op_local_get(s, TMP32_LOCAL_0_IDX); // __AB
    tcg_wasm_out_op_i32_const(s, 8);
    tcg_wasm_out_op_i32_rotr(s);
    tcg_wasm_out_op_local_set(s, TMP32_LOCAL_0_IDX); // B__A

    tcg_wasm_out_op_local_get(s, TMP32_LOCAL_0_IDX);
    tcg_wasm_out_op_i32_const(s, 0x000000ff);
    tcg_wasm_out_op_i32_and(s); // ___A

    tcg_wasm_out_op_local_get(s, TMP32_LOCAL_0_IDX);
    tcg_wasm_out_op_i32_const(s, 0xff000000);
    tcg_wasm_out_op_i32_and(s);
    tcg_wasm_out_op_i32_const(s, 16);
    if (flags & TCG_BSWAP_OS) {
        tcg_wasm_out_op_i32_shr_s(s); // SSB_
    } else {
        tcg_wasm_out_op_i32_shr_u(s); // 00B_
    }

    tcg_wasm_out_op_i32_or(s); // **BA
    tcg_wasm_out_op_i64_extend_i32_u(s);
    tcg_wasm_out_op_global_set_r(s, dest);
}

static void tcg_wasm_out_ctx_i32_store_const(TCGContext *s, int off, int32_t v)
{
    tcg_wasm_out_op_local_get(s, CTX_IDX);
    tcg_wasm_out_op_i32_const(s, v);
    tcg_wasm_out_op_i32_store(s, 0, off);
}

static void tcg_wasm_out_ctx_i32_store_r(TCGContext *s, int off, TCGReg r0)
{
    tcg_wasm_out_op_local_get(s, CTX_IDX);
    tcg_wasm_out_op_global_get_r(s, r0);
    tcg_wasm_out_op_i32_wrap_i64(s);
    tcg_wasm_out_op_i32_store(s, 0, off);
}

static void tcg_wasm_out_ctx_i32_load(TCGContext *s, int off)
{
    tcg_wasm_out_op_local_get(s, CTX_IDX);
    tcg_wasm_out_op_i32_load(s, 0, off);
}

static void tcg_wasm_out_label_idx(TCGContext *s, int label)
{
    int block_idx = wasm_alloc_block_idx(s);
    gc_unsunk = true;
    te_reset();
    wasm_add_label_context(s, label, block_idx);

    tcg_wasm_out_op_end(s); // end if of the previous block

    // following block
    tcg_wasm_out_bp_get(s);
    tcg_wasm_out_op_i64_const(s, block_idx);
    tcg_wasm_out_op_i64_le_u(s);
    tcg_wasm_out_op_if_noret(s);
    env_cached = false;
    memset(wxc_rs_idx, -1, sizeof(wxc_rs_idx));
    wxc_at_label(label - 1);        /* xmmcache: a label is a control-flow join */
}

__thread int current_label[100];
__thread int current_label_pos;

static void tcg_out_label_cb(TCGContext *s, TCGLabel *l)
{
    if (unlikely(current_label_pos >= ARRAY_SIZE(current_label))) {
        tcg_raise_tb_overflow(s);   /* retranslate smaller; was an unchecked OOB write */
    }
    current_label[current_label_pos++] = l->id;
    tcg_wasm_out_label_idx(s, l->id + 1);
}

static void tcg_wasm_out_op_br_to_label(TCGContext *s, TCGLabel *l, bool br_if)
{
    int toploop_depth = 1;
    wxc_at_branch(l->id);
    if (br_if) {
        if (l == s->exitreq_label) {
            bb_hint_next(0);
        }
        tcg_wasm_out_op_if_noret(s);
        toploop_depth++;
    }
    tcg_wasm_out8(s, 0x42); // i64.const
    wasm_add_label_block_ptr_placeholder(l->id + 1, cur_wasm_ptr(s));
    tcg_wasm_out8(s, 0x80); // filled before instantiation
    tcg_wasm_out8(s, 0x80);
    tcg_wasm_out8(s, 0x80);
    tcg_wasm_out8(s, 0x80);
    tcg_wasm_out8(s, 0x00);
    tcg_wasm_out_bp_set(s);
    bool found = false;
    for (int i = 0; i < current_label_pos; i++) {
        if (current_label[i] == l->id) {
            found = true;
            break;
        }
    }
    if (found) {
        tb_resumes = true;
        tcg_wasm_out_op_br(s, toploop_depth); // br to the top of loop
    } else {
        tcg_wasm_out_op_br(s, toploop_depth - 1); // br to the end of the current block
    }
    if (br_if) {
        tcg_wasm_out_op_end(s);
    }
}

static void tcg_wasm_out_br(TCGContext *s, TCGLabel *l)
{
    tcg_wasm_out_op_br_to_label(s, l, false);
}

static void tcg_wasm_out_brcond_i32(TCGContext *s, TCGCond cond, TCGReg arg1,
                           TCGReg arg2, TCGLabel *l)
{
    tcg_wasm_out_op_cond_i32(s, cond, arg1, arg2);
    tcg_wasm_out_op_br_to_label(s, l, true);
}

static void tcg_wasm_out_brcond_i64(TCGContext *s, TCGCond cond, TCGReg arg1,
                           TCGReg arg2, TCGLabel *l)
{
    tcg_wasm_out_op_cond_i64(s, cond, arg1, arg2);
    tcg_wasm_out_op_br_to_label(s, l, true);
}

static void tcg_wasm_out_exit_tb(TCGContext *s, uintptr_t arg)
{
    gc_exact(true);
    tcg_wasm_out_ctx_i32_store_const(s, TB_PTR_OFF, 0);
    tcg_wasm_out_op_i32_const(s, (int32_t)arg);
    tcg_wasm_out_op_return(s);
}

/*
 * Bootbox TB chaining (see wasm32.h). Emitted where a TB has already stored the next TB into
 * ctx.tb_ptr (+ do_init = 1) and is about to return 0 to the dispatcher: if the successor (in
 * TMP32_LOCAL_0, non-zero) has a live compiled instance on this core and the chain budget isn't
 * spent, tail-call it instead. Mirrors get_instance_running_local(): slot = *(tb + export_vec_off),
 * slot->tb must still be this TB, slot->fidx is its function-table index. Anything else falls
 * through to the original return. TMP32_LOCAL_ENV_IDX is free here (the TB is exiting).
 */
static void tcg_wasm_out_chain(TCGContext *s)
{
    bootbox_tune_init();
    if (!wasm_tail_chain) {
        return;
    }
    /* if (--ctx.chain_budget > 0) */
    tcg_wasm_out_op_local_get(s, CTX_IDX);
    tcg_wasm_out_ctx_i32_load(s, CHAIN_BUDGET_OFF);
    tcg_wasm_out_op_i32_const(s, 1);
    tcg_wasm_out8(s, 0x6b);                                    /* i32.sub */
    tcg_wasm_out_op_local_tee(s, TMP32_LOCAL_ENV_IDX);
    tcg_wasm_out_op_i32_store(s, 0, CHAIN_BUDGET_OFF);
    tcg_wasm_out_op_local_get(s, TMP32_LOCAL_ENV_IDX);
    tcg_wasm_out_op_i32_const(s, 0);
    tcg_wasm_out8(s, 0x4a);                                    /* i32.gt_s */
    tcg_wasm_out_op_if_hint(s, 1);

    /*   slot = *(tb + ctx.export_vec_off); if (slot) */
    tcg_wasm_out_op_local_get(s, TMP32_LOCAL_0_IDX);
    tcg_wasm_out_ctx_i32_load(s, EXPORT_VEC_OFF_OFF);
    tcg_wasm_out_op_i32_add(s);
    tcg_wasm_out_op_i32_load(s, 0, 0);
    tcg_wasm_out_op_local_tee(s, TMP32_LOCAL_ENV_IDX);
    tcg_wasm_out_op_if_hint(s, 1);

    /*     if (slot->tb == tb) { slot->used = 1; return_call_indirect(ctx, slot->fidx) } */
    tcg_wasm_out_op_local_get(s, TMP32_LOCAL_ENV_IDX);
    tcg_wasm_out_op_i32_load(s, 0, 0);
    tcg_wasm_out_op_local_get(s, TMP32_LOCAL_0_IDX);
    tcg_wasm_out_op_i32_eq(s);
    tcg_wasm_out_op_if_hint(s, 1);
    tcg_wasm_out_op_local_get(s, TMP32_LOCAL_ENV_IDX);
    tcg_wasm_out_op_i32_const(s, 1);
    tcg_wasm_out_op_i32_store(s, 0, INSTANCE_USED_OFF);
    tcg_wasm_out_op_local_get(s, CTX_IDX);
    tcg_wasm_out_op_local_get(s, TMP32_LOCAL_ENV_IDX);
    tcg_wasm_out_op_i32_load(s, 0, 4);
    if (wasm_chain_nested) {
        tcg_wasm_out8(s, 0x11);                                /* call_indirect */
        tcg_wasm_out8(s, 0x00);                                /*   type 0: (i32) -> i32 */
        tcg_wasm_out8(s, 0x00);                                /*   table 0: env.table */
        tcg_wasm_out_op_return(s);                             /* return its result */
    } else {
        tcg_wasm_out8(s, 0x13);                                /* return_call_indirect */
        tcg_wasm_out8(s, 0x00);                                /*   type 0: (i32) -> i32 */
        tcg_wasm_out8(s, 0x00);                                /*   table 0: env.table */
    }
    tcg_wasm_out_op_end(s);
    tcg_wasm_out_op_end(s);
    tcg_wasm_out_op_end(s);
    env_cached = false;
}

/* the jump itself (the operands are filled in by bb_region_build) */
static void tcg_wasm_out_region_jump(TCGContext *s, struct bb_rhop *h, int patch)
{
    if (gc_on && gc_unsunk) {
        struct bb_gcent *e = gc_new(patch & 0xff, 6);
        e->reg = patch >> 8;
        e->len = 0;
    }
    if (bb_fast_hop) {
        /* the hook comes before goto_tb/goto_ptr store the successor. A fast entry needs no do_init
         * (it is 0 already) and a jump to itself neither: bb_region_build blanks those stores */
        h->tbptr = cur_sub_buf_off_rel();
        tcg_wasm_out_op_local_get(s, CTX_IDX);
        tcg_wasm_out_op_local_get(s, TMP32_LOCAL_0_IDX);
        tcg_wasm_out_op_i32_store(s, 0, TB_PTR_OFF);
        h->doinit = cur_sub_buf_off_rel();
        tcg_wasm_out_ctx_i32_store_const(s, DO_INIT_OFF, 1);
        h->end = cur_sub_buf_off_rel();
    }
    tcg_wasm_out8(s, 0x41);                                    /* i32.const <sel> */
    h->sel = cur_sub_buf_off_rel();
    tcg_wasm_out8(s, 0x80); tcg_wasm_out8(s, 0x00);
    tcg_wasm_out_op_local_set(s, TMP32_LOCAL_ENV_IDX);
    tcg_wasm_out_op_i64_const(s, 0);
    tcg_wasm_out_bp_set(s);
    tcg_wasm_out8(s, 0x0c);                                    /* br <region loop> */
    h->br = cur_sub_buf_off_rel();
    tcg_wasm_out8(s, 0x80); tcg_wasm_out8(s, 0x00);
}

/*
 * Bootbox regions: the successor (TMP32_LOCAL_0, already stored to ctx.tb_ptr with do_init = 1) is
 * compared with the TB this jump was linked to when the region was assembled. On a match the next
 * TB is the region member `sel`: pick it (TMP32_LOCAL_ENV carries the selector to the region's
 * br_table), clear the block pointer and branch to the region loop. As emitted (constant 1, never
 * equal to a successor, not even to the 0 of a failed lookup; br 0) it does nothing, which is what a TB compiled alone keeps.
 * The live jump slot is still what decides: an unlinked or re-linked jump no longer matches.
 */
static void tcg_wasm_out_region_hook(TCGContext *s, int which)
{
    if (!wasm_region_k || !wasm_reg_locals || !wasm_tail_chain) {
        return;
    }
    if ((which & 2) && !wasm_region_ind) {
        return;
    }
    struct bb_rpatch *r = bb_rpatch_new(BB_RPATCH_GOTO);
    r->link = which & 4;
    which &= 3;
    r->which = which;
    r->val = 0;
    r->tci_off = 0;
    r->stale = gc_stale || gc_tstale;
    if (which == 2) {
        r->tci_off = tcg_current_code_size(s);
        r->val = bb_ind_pending;
        bb_ind_pending = 0;
    }
    /* i32.const 0 (never), or <successor> == <target> when the jump is linked inside the region */
    r->off = cur_sub_buf_off_rel();
    tcg_wasm_out8(s, 0x41); tcg_wasm_out8(s, 0x00);
    for (int i = 0; i < 9; i++) {
        tcg_wasm_out8(s, 0x01);
    }
    if (which < 2) {
        bb_hint_next(1);                    /* a direct jump stays linked */
    }
    tcg_wasm_out_op_if_noret(s);
    if (r->stale && gc_on) {
        /* i32.const 0, or `no helper changed the registers on this pass`: the quick way */
        r->off8 = cur_sub_buf_off_rel();
        tcg_wasm_out8(s, 0x41); tcg_wasm_out8(s, 0x00); tcg_wasm_out8(s, 0x01);
        tcg_wasm_out_op_if_noret(s);
        tcg_wasm_out_region_jump(s, &r->hop[1], r - bb_rpatch);
        tcg_wasm_out_op_end(s);
    }
    tcg_wasm_out_region_jump(s, &r->hop[0], r - bb_rpatch);
    tcg_wasm_out_op_end(s);
    env_cached = false;
}

static void tcg_wasm_out_goto_ptr(TCGContext *s, TCGReg arg)
{
    if (bb_fast_hop && wasm_tail_chain) {
        tcg_wasm_out_op_global_get_r(s, arg);
        tcg_wasm_out_op_i32_wrap_i64(s);
        tcg_wasm_out_op_local_set(s, TMP32_LOCAL_0_IDX);
        tcg_wasm_out_region_hook(s, 2);
        if (bb_gc_region) {
            for (int i = 0; i < BB_IND_MORE; i++) {
                tcg_wasm_out_region_hook(s, 3);        /* the other places this jump went to */
            }
        }
    }
    gc_exact(true);
    /* chkcut: such a jump to the TB itself takes the way over the chain, which has a budget */
    if (!gc_stale && !gc_tstale && !(gc_on && bb_chk_cut)) {
        tcg_wasm_out_op_global_get_r(s, arg);
        tcg_wasm_out_op_i32_wrap_i64(s);
        tcg_wasm_out_ctx_i32_load(s, TB_PTR_OFF);
        tcg_wasm_out_op_i32_eq(s);
        tcg_wasm_out_op_if_noret(s);
        tcg_wasm_out_op_i64_const(s, 0);
        tcg_wasm_out_bp_set(s);
        tcg_wasm_out_op_br(s, 2); // br to the top of loop
        tcg_wasm_out_op_end(s);
    }

    tcg_wasm_out_ctx_i32_store_r(s, TB_PTR_OFF, arg);
    tcg_wasm_out_ctx_i32_store_const(s, DO_INIT_OFF, 1);
    if (wasm_tail_chain) {
        /* lookup_tb_ptr returns 0 (no epilogue in this port) when the TB isn't found */
        tcg_wasm_out_op_global_get_r(s, arg);
        tcg_wasm_out_op_i32_wrap_i64(s);
        tcg_wasm_out_op_local_tee(s, TMP32_LOCAL_0_IDX);
        tcg_wasm_out_op_if_noret(s);
        /* Bootbox regions: the target this indirect jump had when the region was assembled is a
         * member too - the looked-up TB is compared with it exactly as a direct jump's slot is. */
        if (!bb_fast_hop) {
            tcg_wasm_out_region_hook(s, 2);
        }
        tcg_wasm_out_chain(s);
        tcg_wasm_out_op_end(s);
    }
    bb_ind_pending = 0;
    tcg_wasm_out_op_i32_const(s, 0);
    tcg_wasm_out_op_return(s);
}

static void tcg_wasm_out_goto_tb(TCGContext *s, int which)
{
    if (bb_one_link && bb_gc_region && bb_fast_hop) {
        tcg_wasm_out_region_hook(s, 4 | which);
    }
    tcg_wasm_out_op_i32_const(s, (int32_t)get_jmp_target_addr(s, which));
    tcg_wasm_out_op_i32_load(s, 0, 0);
    tcg_wasm_out_op_local_set(s, TMP32_LOCAL_0_IDX);

    if (bb_fast_hop) {
        tcg_wasm_out_region_hook(s, which);
    }
    gc_exact(false);
    tcg_wasm_out_op_local_get(s, TMP32_LOCAL_0_IDX);
    tcg_wasm_out_op_i32_const(s, 0);
    tcg_wasm_out_op_i32_ne(s);
    tcg_wasm_out_op_if_hint(s, 1);

    if (!gc_stale && !gc_tstale) {
        tcg_wasm_out_op_local_get(s, TMP32_LOCAL_0_IDX);
        tcg_wasm_out_ctx_i32_load(s, TB_PTR_OFF);
        tcg_wasm_out_op_i32_eq(s);
        tcg_wasm_out_op_if_noret(s);
        tcg_wasm_out_op_i64_const(s, 0);
        tcg_wasm_out_bp_set(s);
        tcg_wasm_out_op_br(s, 3); // br to the top of loop
        tcg_wasm_out_op_end(s);
    }
    
    // store jmp target address to buf
    tcg_wasm_out_op_local_get(s, CTX_IDX);
    tcg_wasm_out_op_local_get(s, TMP32_LOCAL_0_IDX);
    tcg_wasm_out_op_i32_store(s, 0, TB_PTR_OFF);
    tcg_wasm_out_ctx_i32_store_const(s, DO_INIT_OFF, 1);
    if (!bb_fast_hop) {
        tcg_wasm_out_region_hook(s, which);
    }
    tcg_wasm_out_chain(s);

    tcg_wasm_out_op_i32_const(s, 0);
    tcg_wasm_out_op_return(s);
    tcg_wasm_out_op_end(s);
}

static void push_arg_i64(TCGContext *s, int *reg_idx, int *stack_offset) {
    if (*reg_idx < NUM_OF_IARG_REGS) {
        tcg_wasm_out_op_global_get_r(s, REG_INDEX_IARG_BASE + *reg_idx);  // arg register
        int addend = 1;
        *reg_idx = *reg_idx + addend;
    } else {
        tcg_wasm_out_op_global_get_r(s, TCG_REG_CALL_STACK);
        tcg_wasm_out_op_i32_wrap_i64(s);
        tcg_wasm_out_op_i64_load(s, 0, *stack_offset);
        int addend = 8;
        *stack_offset = *stack_offset + addend;
    }
}

void gen_func_wrapper_code(TCGContext *s, const tcg_insn_unit *func, const TCGHelperInfo *info, int func_idx)
{
    int nargs;
    unsigned typemask = info->typemask;
    int rettype = typemask & 7;

    if (rettype ==  dh_typecode_i128) {
        // receive 128bit return value via the stack buffer
        tcg_wasm_out_op_global_get_r(s, TCG_REG_CALL_STACK);
        tcg_wasm_out_op_i32_wrap_i64(s);
    }
    
    nargs = 32 - clz32(typemask >> 3);
    nargs = DIV_ROUND_UP(nargs, 3);
    int stack_offset = 0;
    int reg_idx = 0;
    int stack128_base = 0;
    bool cached_128base = false;
    for (int j = 0; j < nargs; ++j) {
        int typecode = extract32(typemask, (j + 1) * 3, 3);
        if (typecode == dh_typecode_void) {
            continue;
        }
        switch (typecode) {
        case dh_typecode_i32:
        case dh_typecode_s32:
        case dh_typecode_ptr:
            push_arg_i64(s, &reg_idx, &stack_offset);
            tcg_wasm_out_op_i32_wrap_i64(s);
            break;
        case dh_typecode_i64:
        case dh_typecode_s64:
            push_arg_i64(s, &reg_idx, &stack_offset);
            break;
        case dh_typecode_i128:
            // copy data to 128stack
            if (!cached_128base) {
                tcg_wasm_out_ctx_i32_load(s, STACK128_OFF);
                tcg_wasm_out_op_i64_extend_i32_s(s);
                tcg_wasm_out_op_local_set(s, TMP64_0_IDX);
                cached_128base = true;
            }

            // push current 128stack pointer
            tcg_wasm_out_op_local_get(s, TMP64_0_IDX);
            tcg_wasm_out_op_i32_wrap_i64(s);
            tcg_wasm_out_op_i32_const(s, stack128_base);
            tcg_wasm_out_op_i32_add(s);

            tcg_wasm_out_op_local_get(s, TMP64_0_IDX);
            tcg_wasm_out_op_i32_wrap_i64(s);
            push_arg_i64(s, &reg_idx, &stack_offset);
            tcg_wasm_out_op_i64_store(s, 0, stack128_base);
            stack128_base += 8;

            tcg_wasm_out_op_local_get(s, TMP64_0_IDX);
            tcg_wasm_out_op_i32_wrap_i64(s);
            push_arg_i64(s, &reg_idx, &stack_offset);
            tcg_wasm_out_op_i64_store(s, 0, stack128_base);
            stack128_base += 8;
            break;
        default:
            g_assert_not_reached();
        }
    }

    tcg_wasm_out_op_call(s, func_idx);

    stack_offset = 0;
    if (rettype != dh_typecode_void) {
        switch (rettype) {
        case dh_typecode_i32:
        case dh_typecode_s32:
        case dh_typecode_ptr:
            tcg_wasm_out_op_i64_extend_i32_s(s);
            tcg_wasm_out_op_global_set_r(s, TCG_REG_R0);
            break;
        case dh_typecode_i64:
        case dh_typecode_s64:
            tcg_wasm_out_op_global_set_r(s, TCG_REG_R0);
            break;
        case dh_typecode_i128:
            tcg_wasm_out_op_global_get_r(s, TCG_REG_CALL_STACK);
            tcg_wasm_out_op_i32_wrap_i64(s);
            tcg_wasm_out_op_i64_load(s, 0, stack_offset);
            tcg_wasm_out_op_global_set_r(s, TCG_REG_R0);
            stack_offset += 8;
            
            tcg_wasm_out_op_global_get_r(s, TCG_REG_CALL_STACK);
            tcg_wasm_out_op_i32_wrap_i64(s);
            tcg_wasm_out_op_i64_load(s, 0, stack_offset);
            tcg_wasm_out_op_global_set_r(s, TCG_REG_R1);
            stack_offset += 8;
            break;
        default:
            g_assert_not_reached();
        }
    }

    return;
}

static void gen_func_type(TCGContext *s, const TCGHelperInfo *info)
{
    int nargs;
    unsigned typemask = info->typemask;
    int rettype = typemask & 7;
    uint8_t * buf_start = wasm_get_helper_types_begin(s);
    uint8_t * buf_ptr = buf_start;
    nargs = 32 - clz32(typemask >> 3);
    nargs = DIV_ROUND_UP(nargs, 3);

    *buf_ptr++ = 0x60;
    uint8_t * buf_ptr_vec_size = buf_ptr;
    *buf_ptr += 0x80;
    *buf_ptr += 0x80;
    *buf_ptr += 0x80;
    *buf_ptr += 0x80;
    *buf_ptr += 0x00;
    *buf_ptr++ = 0; // vector size (placeholder)

    int vec_size = 0;
    
    if (rettype == dh_typecode_i128) {
        *buf_ptr++ = 0x7f; // i32 (stack buffer pointer)
        vec_size++;
    }
    
    for (int j = 0; j < nargs; ++j) {
        int typecode = extract32(typemask, (j + 1) * 3, 3);
        if (typecode == dh_typecode_void) {
            continue;
        }
        switch (typecode) {
        case dh_typecode_i32:
        case dh_typecode_s32:
        case dh_typecode_ptr:
            *buf_ptr++ = 0x7f;
            vec_size++;
            break;
        case dh_typecode_i64:
        case dh_typecode_s64:
            *buf_ptr++ = 0x7e;
            vec_size++;
            break;
        case dh_typecode_i128:
            *buf_ptr++ = 0x7f;
            vec_size++;
            break;
        default:
            g_assert_not_reached();
        }
    }
    fill_uint32_leb128((uintptr_t)buf_ptr_vec_size, vec_size); // fill size

    if ((rettype == dh_typecode_void) || (rettype == dh_typecode_i128)) {
        *buf_ptr++ = 0x0; // no return value
    } else {
        *buf_ptr++ = 0x1;
        switch (rettype) {
        case dh_typecode_i32:
        case dh_typecode_s32:
        case dh_typecode_ptr:
            *buf_ptr++ = 0x7f;
            break;
        case dh_typecode_i64:
        case dh_typecode_s64:
            *buf_ptr++ = 0x7e;
            break;
        default:
            g_assert_not_reached();
        }
    }
    int sz = (uint32_t)(buf_ptr - buf_start);
    wasm_add_helper_types_pos(s, sz);
    return;
}

static void gen_func_type_qemu_ld(TCGContext *s, uint32_t oi)
{
    uint8_t * buf_start = wasm_get_helper_types_begin(s);
    uint8_t * buf_ptr = buf_start;
    *buf_ptr++ = 0x60;
    *buf_ptr++ = 0x4;
    *buf_ptr++ = 0x7f;
    *buf_ptr++ = 0x7e;
    *buf_ptr++ = 0x7f;
    *buf_ptr++ = 0x7f;
    *buf_ptr++ = 0x1;
    MemOp mop = get_memop(oi);
    switch (mop & MO_SSIZE) {
    case MO_UQ:
        *buf_ptr++ = 0x7e;
        break;
    default:
        *buf_ptr++ = 0x7e;
        break;
    }
    int sz = (uint32_t)(buf_ptr - buf_start);
    wasm_add_helper_types_pos(s, sz);
}

static void gen_func_type_qemu_st(TCGContext *s, uint32_t oi)
{
    uint8_t * buf_start = wasm_get_helper_types_begin(s);
    uint8_t * buf_ptr = buf_start;
    *buf_ptr++ = 0x60;
    *buf_ptr++ = 0x5;
    *buf_ptr++ = 0x7f;
    *buf_ptr++ = 0x7e;
    MemOp mop = get_memop(oi);
    switch (mop & MO_SSIZE) {
    case MO_UQ:
        *buf_ptr++ = 0x7e;
        break;
    default:
        *buf_ptr++ = 0x7f;
        break;
    }
    *buf_ptr++ = 0x7f;
    *buf_ptr++ = 0x7f;
    *buf_ptr++ = 0x0;
    int sz = (uint32_t)(buf_ptr - buf_start);
    wasm_add_helper_types_pos(s, sz);
}

/*
 * Bootbox: SSE float arithmetic as native wasm float/SIMD ops.
 *
 * Every SSE float instruction was a helper call (~7 ns each on the Mac harness); they dominate
 * scalar-FP code (CPU-Z's benchmark) and llvmpipe's JIT'd shaders (packed). When the guest's
 * MXCSR is round-to-nearest with FTZ/DAZ off and neither the inputs nor the result is a NaN,
 * IEEE binary32/64 arithmetic gives bit-identical results to softfloat, so the op runs inline;
 * otherwise the original helper runs, unchanged. min/max are exact even for NaN and +-0 (they
 * are compare+select, like FPU_MIN/FPU_MAX). The one deliberate difference: MXCSR's sticky
 * exception flags are not updated on the fast path.
 * The result is staged in scratch (the TCG call-args area, unused by these pointer-only helpers)
 * so a NaN result can still fall back to the helper with d, v and s untouched.
 * These helpers never unwind (no I/O, no coroutines), so no rewind block split is needed.
 * Byte sequences validated in /Volumes/D/ai_cache/bootbox-harness/mbench/fpinline-test.js.
 */
#define WFP_ARG(n) (REG_INDEX_IARG_BASE + (n))

static void wfp_ptr(TCGContext *s, int global_idx)
{
    tcg_wasm_out_op_global_get_r(s, global_idx);
    tcg_wasm_out_op_i32_wrap_i64(s);
}

static void wfp_simd(TCGContext *s, uint32_t op)
{
    tcg_wasm_out8(s, 0xfd);
    tcg_wasm_out_leb128_uint32_t(s, op);
}

static void wfp_load(TCGContext *s, int ptr_global, int kind)
{
    wfp_ptr(s, ptr_global);
    if (kind >= WFP_PS) {
        wfp_simd(s, 0x00);                                     /* v128.load */
        tcg_wasm_out_leb128_uint32_t(s, 0);
        tcg_wasm_out_leb128_uint32_t(s, 0);
    } else {
        tcg_wasm_out_op_loadstore(s, kind == WFP_SD ? 0x2b : 0x2a, 0, 0);   /* f64/f32.load */
    }
}

static void wfp_store(TCGContext *s, int kind)
{
    if (kind >= WFP_PS) {
        wfp_simd(s, 0x0b);                                     /* v128.store */
        tcg_wasm_out_leb128_uint32_t(s, 0);
        tcg_wasm_out_leb128_uint32_t(s, 0);
    } else {
        tcg_wasm_out_op_loadstore(s, kind == WFP_SD ? 0x39 : 0x38, 0, 0);   /* f64/f32.store */
    }
}

/* Pushes i32 1 if the value at ptr (any lane, for packed kinds) is a NaN: x != x. */
static void wfp_isnan(TCGContext *s, int ptr_global, int kind)
{
    static const uint8_t ne[WFP_NKINDS] = { 0x5c, 0x62, 0x42, 0x48, 0x42, 0x48 };
    wfp_load(s, ptr_global, kind);
    wfp_load(s, ptr_global, kind);
    if (kind >= WFP_PS) {
        wfp_simd(s, ne[kind]);
        wfp_simd(s, 0x53);                                     /* v128.any_true */
    } else {
        tcg_wasm_out8(s, ne[kind]);
    }
}

static void wfp_f32_const(TCGContext *s, float f)
{
    uint32_t u;
    memcpy(&u, &f, 4);
    tcg_wasm_out8(s, 0x43);
    for (int i = 0; i < 4; i++) {
        tcg_wasm_out8(s, (u >> (8 * i)) & 0xff);
    }
}

static void wfp_f64_const(TCGContext *s, double d)
{
    uint64_t u;
    memcpy(&u, &d, 8);
    tcg_wasm_out8(s, 0x44);
    for (int i = 0; i < 8; i++) {
        tcg_wasm_out8(s, (u >> (8 * i)) & 0xff);
    }
}

/* Slow-path tail shared by the guarded shapes: end $slow, exact helper call, end $done. */
/* the call itself, for the emitters that have more to do in the slow path */
static void wfp_slow_body(TCGContext *s, const tcg_insn_unit *func, const TCGHelperInfo *info)
{
    int func_idx = get_wasm_helper_idx(s, (int)func);
    if (func_idx < 0) {
        func_idx = wasm_register_helper_alloc_num(s);
        wasm_register_helper(s, func_idx, (int)func);
        gen_func_type(s, info);
    }
    tcg_wasm_out_ctx_i32_load(s, HELPER_RET_TB_PTR_OFF);
    tcg_wasm_out_op_i32_const(s, (int32_t)((intptr_t)s->code_ptr + bb_code_bias));
    tcg_wasm_out_op_i32_store(s, 0, 0);
    gen_func_wrapper_code(s, func, info, func_idx);
}

static void wfp_slow_call(TCGContext *s, const tcg_insn_unit *func, const TCGHelperInfo *info)
{
    int func_idx = get_wasm_helper_idx(s, (int)func);
    if (func_idx < 0) {
        func_idx = wasm_register_helper_alloc_num(s);
        wasm_register_helper(s, func_idx, (int)func);
        gen_func_type(s, info);
    }
    tcg_wasm_out_op_br(s, 1);                                  /* br $done */
    tcg_wasm_out_op_end(s);                                    /* end $slow */
    tcg_wasm_out_ctx_i32_load(s, HELPER_RET_TB_PTR_OFF);
    tcg_wasm_out_op_i32_const(s, (int32_t)((intptr_t)s->code_ptr + bb_code_bias));
    tcg_wasm_out_op_i32_store(s, 0, 0);
    gen_func_wrapper_code(s, func, info, func_idx);
    tcg_wasm_out_op_end(s);                                    /* end $done */
}

/*
 * Scalar compares and conversions (same rules as below: exact results, flags not updated).
 *  comis/ucomis: CC_SRC = unordered ? Z|P|C : a < b ? C : a == b ? Z : 0 (slow only under DAZ)
 *  cvtt*2si/sq: saturating wasm truncate + range check = x86's "integer indefinite" (no slow path)
 *  cvtsi/sq2ss/sd: exact under round-to-nearest (cvtsi2sd is always exact)
 *  cvtss2sd/cvtsd2ss: promote/demote, slow for NaN input or a non-default MXCSR
 */
extern __thread bool wasm_fp_locals;
static int wfp_local(int kind, int i);
static void wfp_local_isnan(TCGContext *s, int loc, int kind);
static void wfp_copy_upper(TCGContext *s, int d, int v, int kind);

/* Pushes the float at ptr: from local `loc` when it was loaded there once (loc >= 0), else memory. */
static void wfp_get(TCGContext *s, int ptr_global, int kind, int loc)
{
    if (loc >= 0) {
        tcg_wasm_out_op_local_get(s, loc);
    } else {
        wfp_load(s, ptr_global, kind);
    }
}

/*
 * Pushes a scalar float operand (kind WFP_SS/SD) that helper pointer argument ptr_global points to:
 * from an xmmcache local when env offset off (-1 = unknown) is cached, else from memory - keeping a
 * copy as a new entry when cacheable.
 */
static void wxc_fp_operand(TCGContext *s, int ptr_global, int32_t off, int kind)
{
    int xk = kind == WFP_SD ? WXC_F64 : WXC_F32, xsz = kind == WFP_SD ? 8 : 4;
    if (off >= 0 && wxc_cacheable(off, xsz)) {
        int e = wxc_find_kind(off, xk);
        if (e < 0) {
            e = wxc_find(off, xsz);
        }
        if (e >= 0) {
            bool conv = wxc[e].kind != xk && (wasm_xmmcache_enabled & 8);
            wxc_push(s, e, xk);
            if (conv) {                                         /* keep the float form as well */
                e = wxc_alloc(xk);
                tcg_wasm_out_op_local_tee(s, WXC_LOCAL(e));
                wxc_set(e, off, xk);
            }
        } else {
            wxc_load_mem(s, off, xk);
        }
        return;
    }
    wfp_load(s, ptr_global, kind);
}

static bool tcg_wasm_out_fp_inline_x(TCGContext *s, const tcg_insn_unit *func,
                                     const TCGHelperInfo *info, const WasmFpInline *t, int x)
{
    int env = WFP_ARG(0), a1 = WFP_ARG(1), a2 = WFP_ARG(2), a3 = WFP_ARG(3);
    int r0 = tcg_target_reg_index[TCG_REG_R0];

    switch (x) {
    case WFPX_UCOMISS: case WFPX_COMISS: case WFPX_UCOMISD: case WFPX_COMISD: {
        int kind = (x == WFPX_UCOMISS || x == WFPX_COMISS) ? WFP_SS : WFP_SD;
        /* each operand is read once (into a float local) instead of four times */
        int A = wasm_reg_locals ? wfp_local(kind, 0) : -1, B = wasm_reg_locals ? wfp_local(kind, 1) : -1;
        tcg_wasm_out8(s, 0x02); tcg_wasm_out8(s, 0x40);       /* block $done */
        tcg_wasm_out8(s, 0x02); tcg_wasm_out8(s, 0x40);       /* block $slow */
        if (wxc_on() && (wasm_xmmcache_enabled & 4)) {
            wxc_guard(s, t);                                   /* stricter than DAZ alone; usually already in a local */
        } else {
            wfp_ptr(s, env);
            tcg_wasm_out_op_loadstore(s, 0x2d, 0, t->daz_off);
        }
        /* operands first (before the branch): an xmmcache entry made here must be set on both paths */
        if (A >= 0) {
            wasm_fp_locals = true;
            wxc_fp_operand(s, a1, wxc_on() ? wxc_argoff(1) : -1, kind);   /* xmmcache */
            tcg_wasm_out_op_local_set(s, A);
            wxc_fp_operand(s, a2, wxc_on() ? wxc_argoff(2) : -1, kind);
            tcg_wasm_out_op_local_set(s, B);
        }
        bb_hint_next(0); tcg_wasm_out8(s, 0x0d); tcg_wasm_out8(s, 0);           /* br_if $slow */
        tcg_wasm_out_op_i32_const(s, 0x45);                    /* CC_Z | CC_P | CC_C */
        tcg_wasm_out_op_i32_const(s, 0x01);                    /* CC_C */
        tcg_wasm_out_op_i32_const(s, 0x40);                    /* CC_Z */
        tcg_wasm_out_op_i32_const(s, 0);
        wfp_get(s, a1, kind, A);
        wfp_get(s, a2, kind, B);
        tcg_wasm_out8(s, kind == WFP_SS ? 0x5b : 0x61);        /* eq */
        tcg_wasm_out8(s, 0x1b);                                /* select */
        wfp_get(s, a1, kind, A);
        wfp_get(s, a2, kind, B);
        tcg_wasm_out8(s, kind == WFP_SS ? 0x5d : 0x63);        /* lt */
        tcg_wasm_out8(s, 0x1b);
        if (A >= 0) {
            wfp_local_isnan(s, A, kind);
            wfp_local_isnan(s, B, kind);
        } else {
            wfp_isnan(s, a1, kind);
            wfp_isnan(s, a2, kind);
        }
        tcg_wasm_out_op_i32_or(s);
        tcg_wasm_out8(s, 0x1b);
        tcg_wasm_out_op_i64_extend_i32_u(s);
        tcg_wasm_out_op_global_set_r(s, r0);                   /* the helper's return: new CC_SRC */
        wfp_slow_call(s, func, info);
        wxc_call_handled = true;                               /* writes no vector register */
        return true;
    }
    case WFPX_CVTTSS2SI: case WFPX_CVTTSD2SI: case WFPX_CVTTSS2SQ: case WFPX_CVTTSD2SQ: {
        bool src64 = x == WFPX_CVTTSD2SI || x == WFPX_CVTTSD2SQ;
        bool dst64 = x == WFPX_CVTTSS2SQ || x == WFPX_CVTTSD2SQ;
        int kind = src64 ? WFP_SD : WFP_SS;
        int A = wasm_reg_locals ? wfp_local(kind, 0) : -1;     /* the source, read once */
        wxc_fp_operand(s, a1, wxc_on() ? wxc_argoff(1) : -1, kind);   /* xmmcache */
        if (A >= 0) {
            wasm_fp_locals = true;
            tcg_wasm_out_op_local_tee(s, A);
        }
        tcg_wasm_out8(s, 0xfc);                                /* i32/i64.trunc_sat_f32/f64_s */
        tcg_wasm_out8(s, (dst64 ? 4 : 0) + (src64 ? 2 : 0));
        if (dst64) {
            tcg_wasm_out_op_i64_const(s, INT64_MIN);
        } else {
            tcg_wasm_out_op_i32_const(s, INT32_MIN);
        }
        /* in range (NaN compares false) ? truncated : integer indefinite */
        wfp_get(s, a1, kind, A);
        if (src64) {
            if (dst64) {
                wfp_f64_const(s, -9223372036854775808.0);
                tcg_wasm_out8(s, 0x66);                        /* f64.ge */
            } else {
                wfp_f64_const(s, -2147483649.0);
                tcg_wasm_out8(s, 0x64);                        /* f64.gt */
            }
            wfp_get(s, a1, kind, A);
            wfp_f64_const(s, dst64 ? 9223372036854775808.0 : 2147483648.0);
            tcg_wasm_out8(s, 0x63);                            /* f64.lt */
        } else {
            wfp_f32_const(s, dst64 ? -9223372036854775808.0f : -2147483648.0f);
            tcg_wasm_out8(s, 0x60);                            /* f32.ge */
            wfp_get(s, a1, kind, A);
            wfp_f32_const(s, dst64 ? 9223372036854775808.0f : 2147483648.0f);
            tcg_wasm_out8(s, 0x5d);                            /* f32.lt */
        }
        tcg_wasm_out8(s, 0x71);                                /* i32.and */
        tcg_wasm_out8(s, 0x1b);                                /* select */
        if (!dst64) {
            tcg_wasm_out8(s, 0xac);                            /* i64.extend_i32_s */
        }
        tcg_wasm_out_op_global_set_r(s, r0);
        wxc_call_handled = true;                               /* writes no vector register */
        return true;
    }
    case WFPX_CVTSI2SS: case WFPX_CVTSI2SD: case WFPX_CVTSQ2SS: case WFPX_CVTSQ2SD: {
        bool to64 = x == WFPX_CVTSI2SD || x == WFPX_CVTSQ2SD;
        bool from64 = x == WFPX_CVTSQ2SS || x == WFPX_CVTSQ2SD;
        bool exact = x == WFPX_CVTSI2SD;
        int32_t off = wxc_v128_on() ? wxc_argoff(1) : -1;
        int fk = to64 ? WXC_F64 : WXC_F32, fe = -1, ve = -1;
        if (!exact) {
            tcg_wasm_out8(s, 0x02); tcg_wasm_out8(s, 0x40);   /* block $done */
            tcg_wasm_out8(s, 0x02); tcg_wasm_out8(s, 0x40);   /* block $slow */
            if (off >= 0) {
                wxc_guard(s, t);
            } else {
                wfp_ptr(s, env);
                tcg_wasm_out_op_loadstore(s, 0x2d, 0, t->round_off);
            }
            bb_hint_next(0); tcg_wasm_out8(s, 0x0d); tcg_wasm_out8(s, 0);       /* br_if $slow */
        }
        if (off >= 0 && wxc_cacheable(off, 16)) {              /* xmmcache: the result stays in locals too */
            ve = wxc_find_kind(off, WXC_V128);
            wxc_kill(off, to64 ? 8 : 4);
            fe = wxc_alloc(fk);
            if (ve < 0) {
                wfp_ptr(s, a1);
            }
            tcg_wasm_out_op_global_get_r(s, a2);
            if (!from64) {
                tcg_wasm_out_op_i32_wrap_i64(s);
            }
            tcg_wasm_out8(s, to64 ? (from64 ? 0xb9 : 0xb7) : (from64 ? 0xb4 : 0xb2));
            if (ve >= 0) {
                tcg_wasm_out_op_local_set(s, WXC_LOCAL(fe));
                wxc_commit_lane0(s, ve, off, WXC_LOCAL(fe), to64);
            } else {
                tcg_wasm_out_op_local_tee(s, WXC_LOCAL(fe));
                wfp_store(s, to64 ? WFP_SD : WFP_SS);
            }
            if (!exact) {
                tcg_wasm_out_op_br(s, 1);                      /* br $done */
                tcg_wasm_out_op_end(s);                        /* end $slow */
                wfp_slow_body(s, func, info);
                wxc_env(s);
                tcg_wasm_out_op_loadstore(s, wxc_load_op(fk), 0, (uint32_t)off);
                tcg_wasm_out_op_local_set(s, WXC_LOCAL(fe));
                if (ve >= 0) {
                    wxc_env(s);
                    wxc_simd_mem(s, 0x00, off);
                    tcg_wasm_out_op_local_set(s, WXC_LOCAL(ve));
                }
                tcg_wasm_out_op_end(s);                        /* end $done */
            }
            wxc_set(fe, off, fk);
            if (ve >= 0) {
                wxc_set(ve, off, WXC_V128);
            }
            wxc_call_handled = true;
            return true;
        }
        wfp_ptr(s, a1);
        tcg_wasm_out_op_global_get_r(s, a2);
        if (!from64) {
            tcg_wasm_out_op_i32_wrap_i64(s);
        }
        /* f32.convert_i32_s b2, f32.convert_i64_s b4, f64.convert_i32_s b7, f64.convert_i64_s b9 */
        tcg_wasm_out8(s, to64 ? (from64 ? 0xb9 : 0xb7) : (from64 ? 0xb4 : 0xb2));
        wfp_store(s, to64 ? WFP_SD : WFP_SS);
        if (!exact) {
            wfp_slow_call(s, func, info);
        }
        if (wxc_on()) {                                        /* writes lane 0 of d only */
            if (wxc_argoff(1) >= 0) {
                wxc_kill(wxc_argoff(1), to64 ? 8 : 4);
            } else {
                wxc_reset();
            }
            wxc_call_handled = true;
        }
        return true;
    }
    case WFPX_CVTSS2SD: case WFPX_CVTSD2SS: {
        bool demote = x == WFPX_CVTSD2SS;
        int src_kind = demote ? WFP_SD : WFP_SS;
        tcg_wasm_out8(s, 0x02); tcg_wasm_out8(s, 0x40);       /* block $done */
        tcg_wasm_out8(s, 0x02); tcg_wasm_out8(s, 0x40);       /* block $slow */
        wfp_ptr(s, env);
        tcg_wasm_out_op_loadstore(s, 0x2d, 0, t->daz_off);
        if (demote) {                                          /* rounding + FTZ matter only for demote */
            wfp_ptr(s, env);
            tcg_wasm_out_op_loadstore(s, 0x2d, 0, t->round_off);
            tcg_wasm_out_op_i32_or(s);
            wfp_ptr(s, env);
            tcg_wasm_out_op_loadstore(s, 0x2d, 0, t->ftz_off);
            tcg_wasm_out_op_i32_or(s);
        }
        wfp_isnan(s, a3, src_kind);
        tcg_wasm_out_op_i32_or(s);
        bb_hint_next(0); tcg_wasm_out8(s, 0x0d); tcg_wasm_out8(s, 0);           /* br_if $slow */
        wfp_ptr(s, a1);
        wfp_load(s, a3, src_kind);
        tcg_wasm_out8(s, demote ? 0xb6 : 0xbb);                /* f32.demote_f64 / f64.promote_f32 */
        wfp_store(s, demote ? WFP_SS : WFP_SD);
        wfp_copy_upper(s, a1, a2, demote ? WFP_SS : WFP_SD);   /* keep v's upper lanes */
        wfp_slow_call(s, func, info);
        return true;
    }
    }
    return false;
}

/*
 * Bootbox: float/SIMD locals for the inlined SSE ops (wasm_reg_locals mode). Declared only in TBs
 * that use them (wasm_fp_locals, read by the function header in tcg.c): a, b, r per kind.
 */
#define FPL_F32 31
#define FPL_F64 34
#define FPL_V128 37     /* 4 v128 locals (37-40): A, B, R and the AVX high-half result */
__thread bool wasm_fp_locals;

static int wfp_local(int kind, int i)
{
    return (kind == WFP_SS ? FPL_F32 : kind == WFP_SD ? FPL_F64 : FPL_V128) + i;
}

/* Pushes i32 != 0 unless MXCSR is round-to-nearest with FTZ and DAZ off: one load when the three
 * float_status bytes share 8 bytes (they do: 2, 5, 6), else three. */
static void wfp_mxcsr_check(TCGContext *s, const WasmFpInline *t, int env)
{
    int lo = MIN(t->round_off, MIN(t->ftz_off, t->daz_off));
    int hi = MAX(t->round_off, MAX(t->ftz_off, t->daz_off));
    if (hi - lo < 8) {
        uint64_t mask = (0xffull << (8 * (t->round_off - lo))) | (0xffull << (8 * (t->ftz_off - lo))) |
                        (0xffull << (8 * (t->daz_off - lo)));
        wfp_ptr(s, env);
        tcg_wasm_out_op_i64_load(s, 0, lo);
        tcg_wasm_out_op_i64_const(s, (int64_t)mask);
        tcg_wasm_out_op_i64_and(s);
        tcg_wasm_out_op_i64_eqz(s);
        tcg_wasm_out_op_i32_eqz(s);
    } else {
        wfp_ptr(s, env);
        tcg_wasm_out_op_loadstore(s, 0x2d, 0, t->round_off);   /* i32.load8_u */
        wfp_ptr(s, env);
        tcg_wasm_out_op_loadstore(s, 0x2d, 0, t->ftz_off);
        tcg_wasm_out_op_i32_or(s);
        wfp_ptr(s, env);
        tcg_wasm_out_op_loadstore(s, 0x2d, 0, t->daz_off);
        tcg_wasm_out_op_i32_or(s);
    }
}

/*
 * Scalar ops write lane 0 of d and keep v's upper lanes. Legacy SSE encodes d == v (mulss xmm1, xmm2
 * computes xmm1 = xmm1 * xmm2), so the copy is skipped unless the pointers differ.
 */
static void wfp_copy_upper(TCGContext *s, int d, int v, int kind)
{
    wfp_ptr(s, d);
    wfp_ptr(s, v);
    tcg_wasm_out_op_i32_ne(s);
    tcg_wasm_out_op_if_noret(s);
    if (kind == WFP_SS) {
        wfp_ptr(s, d);
        wfp_ptr(s, v);
        tcg_wasm_out_op_i32_load(s, 0, 4);
        tcg_wasm_out_op_i32_store(s, 0, 4);
    }
    wfp_ptr(s, d);
    wfp_ptr(s, v);
    tcg_wasm_out_op_i64_load(s, 0, 8);
    tcg_wasm_out_op_i64_store(s, 0, 8);
    tcg_wasm_out_op_end(s);
}

/* Pushes i32 1 if local `loc` (any lane, for packed kinds) is a NaN: x != x. */
static void wfp_local_isnan(TCGContext *s, int loc, int kind)
{
    static const uint8_t ne[WFP_NKINDS] = { 0x5c, 0x62, 0x42, 0x48, 0x42, 0x48 };
    tcg_wasm_out_op_local_get(s, loc);
    tcg_wasm_out_op_local_get(s, loc);
    if (kind >= WFP_PS) {
        wfp_simd(s, ne[kind]);
        wfp_simd(s, 0x53);                                     /* v128.any_true */
    } else {
        tcg_wasm_out8(s, ne[kind]);
    }
}

/*
 * AVX (ymm) packed ops: helper(env, d, v, s) on 32-byte registers, done as two 16-byte halves with the
 * same guards as the 128-bit form. Both halves are computed into locals before d is written, so a NaN in
 * the high half still sends the whole op, with its original inputs, to the softfloat helper.
 */
static void wfp_emit_locals_256(TCGContext *s, const tcg_insn_unit *func, const TCGHelperInfo *info,
                                int func_idx, const WasmFpInline *t, int kind, int op,
                                const uint16_t arith[WFP_NKINDS][WFP_NOPS])
{
    int k = kind - 2;                                          /* WFP_PS or WFP_PD */
    bool minmax = op == WFP_MIN || op == WFP_MAX;
    int env = WFP_ARG(0), d = WFP_ARG(1), v = WFP_ARG(2);
    int src = op == WFP_SQRT ? WFP_ARG(2) : WFP_ARG(3);
    int A = wfp_local(k, 0), B = wfp_local(k, 1);
    int R[2] = { wfp_local(k, 2), wfp_local(k, 3) };

    wasm_fp_locals = true;
    tcg_wasm_out8(s, 0x02); tcg_wasm_out8(s, 0x40);           /* block $done */
    tcg_wasm_out8(s, 0x02); tcg_wasm_out8(s, 0x40);           /* block $slow */
    wfp_mxcsr_check(s, t, env);
    bb_hint_next(0); tcg_wasm_out8(s, 0x0d); tcg_wasm_out8(s, 0);               /* br_if $slow */
    for (int h = 0; h < 2; h++) {
        if (op != WFP_SQRT) {
            wfp_ptr(s, v);
            wfp_simd(s, 0x00);                                 /* v128.load offset 16h */
            tcg_wasm_out_leb128_uint32_t(s, 0);
            tcg_wasm_out_leb128_uint32_t(s, 16 * h);
            tcg_wasm_out_op_local_set(s, A);
        }
        wfp_ptr(s, src);
        wfp_simd(s, 0x00);
        tcg_wasm_out_leb128_uint32_t(s, 0);
        tcg_wasm_out_leb128_uint32_t(s, 16 * h);
        tcg_wasm_out_op_local_set(s, B);
        if (minmax) {
            /* FPU_MIN: lt(v, s) ? v : s     FPU_MAX: lt(s, v) ? v : s */
            tcg_wasm_out_op_local_get(s, A);
            tcg_wasm_out_op_local_get(s, B);
            tcg_wasm_out_op_local_get(s, op == WFP_MIN ? A : B);
            tcg_wasm_out_op_local_get(s, op == WFP_MIN ? B : A);
            wfp_simd(s, arith[kind][op]);
            wfp_simd(s, 0x52);                                 /* v128.bitselect */
            tcg_wasm_out_op_local_set(s, R[h]);
        } else {
            if (op != WFP_SQRT) {
                tcg_wasm_out_op_local_get(s, A);
            }
            tcg_wasm_out_op_local_get(s, B);
            wfp_simd(s, arith[kind][op]);
            tcg_wasm_out_op_local_set(s, R[h]);
            /* a NaN result (NaN input, inf-inf, 0/0, sqrt(-1)) goes to softfloat */
            wfp_local_isnan(s, R[h], k);
            bb_hint_next(0); tcg_wasm_out8(s, 0x0d); tcg_wasm_out8(s, 0);       /* br_if $slow */
        }
    }
    for (int h = 0; h < 2; h++) {                              /* commit: d = r */
        wfp_ptr(s, d);
        tcg_wasm_out_op_local_get(s, R[h]);
        wfp_simd(s, 0x0b);                                     /* v128.store offset 16h */
        tcg_wasm_out_leb128_uint32_t(s, 0);
        tcg_wasm_out_leb128_uint32_t(s, 16 * h);
    }
    tcg_wasm_out_op_br(s, 1);                                  /* br $done */
    tcg_wasm_out_op_end(s);                                    /* end $slow */

    tcg_wasm_out_ctx_i32_load(s, HELPER_RET_TB_PTR_OFF);
    tcg_wasm_out_op_i32_const(s, (int32_t)((intptr_t)s->code_ptr + bb_code_bias));
    tcg_wasm_out_op_i32_store(s, 0, 0);
    gen_func_wrapper_code(s, func, info, func_idx);
    tcg_wasm_out_op_end(s);                                    /* end $done */
}

/*
 * The wasm_reg_locals form of the guarded SSE op below: each operand is loaded ONCE into a float
 * local (NaN checks and the op reuse it) and the result goes straight to d - no scratch slot,
 * one MXCSR load. Same guards, same softfloat slow path, bit-identical results (fpcheck).
 */
static void wfp_emit_locals(TCGContext *s, const tcg_insn_unit *func, const TCGHelperInfo *info,
                            int func_idx, const WasmFpInline *t, int kind, int op,
                            const uint16_t arith[WFP_NKINDS][WFP_NOPS])
{
    bool vec = kind >= WFP_PS;
    bool minmax = op == WFP_MIN || op == WFP_MAX;
    int env = WFP_ARG(0), d = WFP_ARG(1), v = WFP_ARG(2);
    int src = (vec && op == WFP_SQRT) ? WFP_ARG(2) : WFP_ARG(3);
    int A = wfp_local(kind, 0), B = wfp_local(kind, 1), R = wfp_local(kind, 2);
    /* xmmcache: scalar ops read their operands from / leave their result in cache locals */
    bool xc = wxc_on() && !vec;
    int xk = kind == WFP_SD ? WXC_F64 : WXC_F32, xsz = kind == WFP_SD ? 8 : 4;
    int32_t d_off = xc ? wxc_argoff(1) : -1, v_off = xc ? wxc_argoff(2) : -1;
    int32_t s_off = xc ? wxc_argoff(src - WFP_ARG(0)) : -1;
    bool same = d_off >= 0 && d_off == v_off;                  /* legacy SSE: d == v, no upper copy */
    int xe = -1, ve = -1;

    wasm_fp_locals = true;
    tcg_wasm_out8(s, 0x02); tcg_wasm_out8(s, 0x40);           /* block $done */
    tcg_wasm_out8(s, 0x02); tcg_wasm_out8(s, 0x40);           /* block $slow */
    if (xc) {
        wxc_guard(s, t);
    } else {
        wfp_mxcsr_check(s, t, env);
    }
    if (op != WFP_SQRT) {
        wxc_fp_operand(s, v, xc ? v_off : -1, kind);
        tcg_wasm_out_op_local_set(s, A);
    }
    wxc_fp_operand(s, src, xc ? s_off : -1, kind);
    tcg_wasm_out_op_local_set(s, B);
    /*
     * x86 NaN propagation and default-NaN sign differ from wasm, so NaNs go to softfloat. Only the
     * RESULT is tested: add/sub/mul/div/sqrt of a NaN input always give a NaN, and d is written
     * after the test, so the slow path still sees the original inputs.
     */
    bb_hint_next(0); tcg_wasm_out8(s, 0x0d); tcg_wasm_out8(s, 0);               /* br_if $slow */

    if (minmax) {
        /* FPU_MIN: lt(v, s) ? v : s     FPU_MAX: lt(s, v) ? v : s */
        tcg_wasm_out_op_local_get(s, A);
        tcg_wasm_out_op_local_get(s, B);
        tcg_wasm_out_op_local_get(s, op == WFP_MIN ? A : B);
        tcg_wasm_out_op_local_get(s, op == WFP_MIN ? B : A);
        if (vec) {
            wfp_simd(s, arith[kind][op]);
            wfp_simd(s, 0x52);                                 /* v128.bitselect */
        } else {
            tcg_wasm_out8(s, arith[kind][op]);
            tcg_wasm_out8(s, 0x1b);                            /* select */
        }
        tcg_wasm_out_op_local_set(s, R);
    } else {
        if (op != WFP_SQRT) {
            tcg_wasm_out_op_local_get(s, A);
        }
        tcg_wasm_out_op_local_get(s, B);
        if (vec) {
            wfp_simd(s, arith[kind][op]);
        } else {
            tcg_wasm_out8(s, arith[kind][op]);
        }
        tcg_wasm_out_op_local_set(s, R);
        wfp_local_isnan(s, R, kind);                           /* e.g. inf-inf, 0/0, sqrt(-1) */
        bb_hint_next(0); tcg_wasm_out8(s, 0x0d); tcg_wasm_out8(s, 0);           /* br_if $slow */
    }

    /* commit: d = r; scalar ops keep v's upper lanes */
    if (xc) {
        /* bytes either path writes: lane 0, plus lanes 1-3 copied from v unless d == v */
        if (d_off >= 0) {
            ve = same && wxc_v128_on() ? wxc_find_kind(d_off, WXC_V128) : -1;
            wxc_kill(d_off, same ? xsz : 16);
            if (wxc_cacheable(d_off, xsz)) {
                xe = wxc_alloc(xk);
            }
        } else {
            wxc_reset();
        }
    }
    if (ve >= 0) {
        if (xe >= 0) {
            tcg_wasm_out_op_local_get(s, R);
            tcg_wasm_out_op_local_set(s, WXC_LOCAL(xe));
        }
        wxc_commit_lane0(s, ve, d_off, R, kind == WFP_SD);
    } else {
        wfp_ptr(s, d);
        tcg_wasm_out_op_local_get(s, R);
        if (xe >= 0) {
            tcg_wasm_out_op_local_tee(s, WXC_LOCAL(xe));
        }
        wfp_store(s, kind);
    }
    if (!vec && !same) {
        wfp_copy_upper(s, d, v, kind);
    }
    tcg_wasm_out_op_br(s, 1);                                  /* br $done */
    tcg_wasm_out_op_end(s);                                    /* end $slow */

    tcg_wasm_out_ctx_i32_load(s, HELPER_RET_TB_PTR_OFF);
    tcg_wasm_out_op_i32_const(s, (int32_t)((intptr_t)s->code_ptr + bb_code_bias));
    tcg_wasm_out_op_i32_store(s, 0, 0);
    gen_func_wrapper_code(s, func, info, func_idx);
    if (xe >= 0) {                                             /* the helper wrote d itself */
        wfp_load(s, d, kind);
        tcg_wasm_out_op_local_set(s, WXC_LOCAL(xe));
    }
    if (ve >= 0) {
        wxc_env(s);
        wxc_simd_mem(s, 0x00, d_off);
        tcg_wasm_out_op_local_set(s, WXC_LOCAL(ve));
    }
    tcg_wasm_out_op_end(s);                                    /* end $done */
    if (xe >= 0) {
        wxc_set(xe, d_off, xk);
    }
    if (ve >= 0) {
        wxc_set(ve, d_off, WXC_V128);
    }
    if (wxc_on()) {
        if (vec) {                                             /* packed: writes d (16 bytes) */
            if (wxc_argoff(1) >= 0) {
                wxc_kill(wxc_argoff(1), 16);
            } else {
                wxc_reset();
            }
        }
        wxc_call_handled = true;
    }
}

static bool tcg_wasm_out_fp_inline(TCGContext *s, const tcg_insn_unit *func,
                                   const TCGHelperInfo *info)
{
    /* f32 / f64 / f32x4 / f64x2: add sub mul div (min max: lt) sqrt */
    static const uint16_t arith[WFP_NKINDS][WFP_NOPS] = {
        { 0x92, 0x93, 0x94, 0x95, 0x5d, 0x5d, 0x91 },
        { 0xa0, 0xa1, 0xa2, 0xa3, 0x63, 0x63, 0x9f },
        { 0xe4, 0xe5, 0xe6, 0xe7, 0x43, 0x43, 0xe3 },
        { 0xf0, 0xf1, 0xf2, 0xf3, 0x49, 0x49, 0xef },
        { 0xe4, 0xe5, 0xe6, 0xe7, 0x43, 0x43, 0xe3 },      /* AVX: the same, on each 16-byte half */
        { 0xf0, 0xf1, 0xf2, 0xf3, 0x49, 0x49, 0xef },
    };
    const WasmFpInline *t;
    int kind, op;

    bootbox_tune_init();
    t = wasm32_fp_inline;
    if (!t || !wasm_fp_inline_enabled) {
        return false;
    }
    for (kind = 0; kind < WFP_NKINDS; kind++) {
        for (op = 0; op < WFP_NOPS; op++) {
            if (t->helper[kind][op] && t->helper[kind][op] == (const void *)func) {
                goto found;
            }
        }
    }
    for (int x = 0; x < WFPX_N; x++) {
        if (t->xhelper[x] && t->xhelper[x] == (const void *)func) {
            return tcg_wasm_out_fp_inline_x(s, func, info, t, x);
        }
    }
    return false;

found:;
    if (kind >= WFP_PS256 && !wasm_reg_locals) {
        return false;                                          /* AVX only in the register-locals form */
    }
    bool vec = kind >= WFP_PS;
    bool minmax = op == WFP_MIN || op == WFP_MAX;
    int env = WFP_ARG(0), d = WFP_ARG(1), v = WFP_ARG(2);
    int src = (vec && op == WFP_SQRT) ? WFP_ARG(2) : WFP_ARG(3);
    int scr = tcg_target_reg_index[TCG_REG_CALL_STACK];

    int func_idx = get_wasm_helper_idx(s, (int)func);
    if (func_idx < 0) {
        func_idx = wasm_register_helper_alloc_num(s);
        wasm_register_helper(s, func_idx, (int)func);
        gen_func_type(s, info);
    }

    if (wasm_reg_locals) {
        if (kind >= WFP_PS256) {
            wfp_emit_locals_256(s, func, info, func_idx, t, kind, op, arith);
        } else {
            wfp_emit_locals(s, func, info, func_idx, t, kind, op, arith);
        }
        return true;
    }

    tcg_wasm_out8(s, 0x02); tcg_wasm_out8(s, 0x40);           /* block $done */
    tcg_wasm_out8(s, 0x02); tcg_wasm_out8(s, 0x40);           /* block $slow */

    /* slow unless MXCSR is round-to-nearest with FTZ and DAZ off */
    wfp_ptr(s, env);
    tcg_wasm_out_op_loadstore(s, 0x2d, 0, t->round_off);       /* i32.load8_u */
    wfp_ptr(s, env);
    tcg_wasm_out_op_loadstore(s, 0x2d, 0, t->ftz_off);
    tcg_wasm_out_op_i32_or(s);
    wfp_ptr(s, env);
    tcg_wasm_out_op_loadstore(s, 0x2d, 0, t->daz_off);
    tcg_wasm_out_op_i32_or(s);
    if (!minmax) {
        /* x86 NaN propagation and default-NaN sign differ from wasm: leave NaNs to softfloat */
        if (op != WFP_SQRT) {
            wfp_isnan(s, v, kind);
            tcg_wasm_out_op_i32_or(s);
        }
        wfp_isnan(s, src, kind);
        tcg_wasm_out_op_i32_or(s);
    }
    bb_hint_next(0); tcg_wasm_out8(s, 0x0d); tcg_wasm_out8(s, 0);               /* br_if $slow */

    /* scratch = v OP s */
    wfp_ptr(s, scr);
    if (minmax) {
        /* FPU_MIN: lt(v, s) ? v : s     FPU_MAX: lt(s, v) ? v : s */
        wfp_load(s, v, kind);
        wfp_load(s, src, kind);
        wfp_load(s, op == WFP_MIN ? v : src, kind);
        wfp_load(s, op == WFP_MIN ? src : v, kind);
        if (vec) {
            wfp_simd(s, arith[kind][op]);
            wfp_simd(s, 0x52);                                 /* v128.bitselect */
        } else {
            tcg_wasm_out8(s, arith[kind][op]);
            tcg_wasm_out8(s, 0x1b);                            /* select */
        }
    } else {
        if (op != WFP_SQRT) {
            wfp_load(s, v, kind);
        }
        wfp_load(s, src, kind);
        if (vec) {
            wfp_simd(s, arith[kind][op]);
        } else {
            tcg_wasm_out8(s, arith[kind][op]);
        }
    }
    wfp_store(s, kind);
    if (!minmax) {
        wfp_isnan(s, scr, kind);                               /* e.g. inf-inf, 0/0, sqrt(-1) */
        bb_hint_next(0); tcg_wasm_out8(s, 0x0d); tcg_wasm_out8(s, 0);           /* br_if $slow */
    }

    /* commit: d = scratch; scalar ops keep v's upper lanes */
    wfp_ptr(s, d);
    wfp_load(s, scr, kind);
    wfp_store(s, kind);
    if (!vec) {
        if (kind == WFP_SS) {
            wfp_ptr(s, d);
            wfp_ptr(s, v);
            tcg_wasm_out_op_i32_load(s, 0, 4);
            tcg_wasm_out_op_i32_store(s, 0, 4);
        }
        wfp_ptr(s, d);
        wfp_ptr(s, v);
        tcg_wasm_out_op_i64_load(s, 0, 8);
        tcg_wasm_out_op_i64_store(s, 0, 8);
    }
    tcg_wasm_out_op_br(s, 1);                                  /* br $done */
    tcg_wasm_out_op_end(s);                                    /* end $slow */

    /* slow path: the exact softfloat helper (GETPC position stored as for any helper) */
    tcg_wasm_out_ctx_i32_load(s, HELPER_RET_TB_PTR_OFF);
    tcg_wasm_out_op_i32_const(s, (int32_t)((intptr_t)s->code_ptr + bb_code_bias));
    tcg_wasm_out_op_i32_store(s, 0, 0);
    gen_func_wrapper_code(s, func, info, func_idx);
    tcg_wasm_out_op_end(s);                                    /* end $done */
    return true;
}

/*
 * Bootbox: x86 SSE integer shuffles/packs/multiplies and packed float<->int conversions as wasm SIMD.
 * llvmpipe's JIT'd shaders (the guest's software OpenGL) are full of pshufd, shufps, punpck, pack and
 * cvtps2dq; each was a helper call (~7 ns + the call's spill/reload). All of these are exact in
 * wasm SIMD: integer ops have one meaning, and the conversions map x86's "integer indefinite"
 * (0x80000000 for NaN/out of range) with a compare + bitselect. cvtps2dq/cvtdq2ps depend on the
 * rounding mode, so they run inline only under MXCSR round-to-nearest (else the helper). Shuffle
 * immediates come from the call op's constant argument (wasm_cur_call_op, set by tcg.c).
 * No slow path can unwind (pure helpers), so no resume block is needed.
 */
#include "tcg/tcg-gvec-desc.h"

/* The value of helper argument i when it is a translation-time constant. */
static bool wsi_const_arg(const tcg_insn_unit *func, int i, int64_t *val)
{
    TCGOp *op = wasm_cur_call_op;
    TCGTemp *ts;

    if (!op || op->opc != INDEX_op_call || tcg_call_func(op) != (void *)func ||
        i >= TCGOP_CALLI(op)) {
        return false;
    }
    ts = arg_temp(op->args[TCGOP_CALLO(op) + i]);
    if (ts->kind != TEMP_CONST) {
        return false;
    }
    *val = ts->val;
    return true;
}

static void wsi_load(TCGContext *s, int ptr_arg)
{
    wfp_ptr(s, WFP_ARG(ptr_arg));
    wfp_simd(s, 0x00);                                         /* v128.load */
    tcg_wasm_out_leb128_uint32_t(s, 0);
    tcg_wasm_out_leb128_uint32_t(s, 0);
}

static void wsi_store(TCGContext *s)
{
    wfp_simd(s, 0x0b);                                         /* v128.store */
    tcg_wasm_out_leb128_uint32_t(s, 0);
    tcg_wasm_out_leb128_uint32_t(s, 0);
}

static void wsi_shuffle(TCGContext *s, const uint8_t lanes[16])
{
    wfp_simd(s, 0x0d);                                         /* i8x16.shuffle */
    for (int i = 0; i < 16; i++) {
        tcg_wasm_out8(s, lanes[i]);
    }
}

static void wsi_const_u32x4(TCGContext *s, uint32_t v)
{
    wfp_simd(s, 0x0c);                                         /* v128.const */
    for (int i = 0; i < 16; i++) {
        tcg_wasm_out8(s, v >> (8 * (i & 3)));
    }
}

/* 32-bit lane L of operand o (0 = first, 1 = second) as shuffle byte indices */
static void wsi_lane32(uint8_t *l, int o, int L)
{
    for (int b = 0; b < 4; b++) {
        l[b] = o * 16 + L * 4 + b;
    }
}

static bool tcg_wasm_out_simd_inline(TCGContext *s, const tcg_insn_unit *func,
                                     const TCGHelperInfo *info)
{
    const WasmSimdInline *e = NULL;
    uint8_t lanes[16];
    int64_t imm = 0;
    int i;

    if (!wasm32_simd_inline || !wasm_simd_inline_enabled) {
        return false;
    }
    for (i = 0; i < wasm32_simd_inline_n; i++) {
        if (wasm32_simd_inline[i].helper == (const void *)func) {
            e = &wasm32_simd_inline[i];
            break;
        }
    }
    for (i = 0; !e && i < wasm32_gvec_inline_n; i++) {
        if (wasm32_gvec_inline[i].helper == (const void *)func) {
            e = &wasm32_gvec_inline[i];
        }
    }
    if (!e) {
        return false;
    }
    if (e->kind >= WSG_3) {
        /* generic gvec helper: inline only a constant desc of exactly 16 bytes, no tail to clear */
        int64_t desc;
        if (!wsi_const_arg(func, e->kind <= WSG_3ORC ? 3 : 2, &desc) ||
            simd_oprsz(desc) != 16 || simd_maxsz(desc) != 16) {
            return false;
        }
        wfp_ptr(s, WFP_ARG(0));
        wsi_load(s, 1);
        switch (e->kind) {
        case WSG_3:
            wsi_load(s, 2);
            wfp_simd(s, e->op);
            break;
        case WSG_3ORC:
            wsi_load(s, 2);
            wfp_simd(s, 0x4d);                                 /* v128.not */
            wfp_simd(s, 0x50);                                 /* v128.or */
            break;
        case WSG_2:
            if (e->op) {
                wfp_simd(s, e->op);
            }
            break;
        case WSG_2I:
            tcg_wasm_out_op_i32_const(s, simd_data(desc));
            wfp_simd(s, e->op);
            break;
        }
        wsi_store(s);
        return true;
    }
    switch (e->kind) {
    case WSI_PSHUFD: case WSI_PSHUFLW: case WSI_PSHUFHW:
        if (!wsi_const_arg(func, 2, &imm)) {
            return false;
        }
        break;
    case WSI_SHUFPS: case WSI_SHUFPD:
        if (!wsi_const_arg(func, 3, &imm)) {
            return false;
        }
        break;
    }

    switch (e->kind) {
    case WSI_SHUF:                                             /* (env, d, v, s) */
    case WSI_OP:
        wfp_ptr(s, WFP_ARG(1));
        wsi_load(s, 2);
        wsi_load(s, 3);
        if (e->kind == WSI_SHUF) {
            wsi_shuffle(s, e->lanes);
        } else {
            wfp_simd(s, e->op);
        }
        wsi_store(s);
        return true;
    case WSI_PMULUDQ:
        wfp_ptr(s, WFP_ARG(1));
        wsi_load(s, 2);
        wfp_simd(s, 0x0c);                                     /* v128.const low-dword mask */
        for (i = 0; i < 16; i++) {
            tcg_wasm_out8(s, (i & 7) < 4 ? 0xff : 0);
        }
        wfp_simd(s, 0x4e);                                     /* v128.and */
        wsi_load(s, 3);
        wfp_simd(s, 0x0c);
        for (i = 0; i < 16; i++) {
            tcg_wasm_out8(s, (i & 7) < 4 ? 0xff : 0);
        }
        wfp_simd(s, 0x4e);
        wfp_simd(s, 0xd5);                                     /* i64x2.mul */
        wsi_store(s);
        return true;
    case WSI_PMULH:
        wfp_ptr(s, WFP_ARG(1));
        wsi_load(s, 2);
        wsi_load(s, 3);
        wfp_simd(s, e->op);                                    /* i32x4.extmul_low_i16x8_s/u */
        wsi_load(s, 2);
        wsi_load(s, 3);
        wfp_simd(s, e->op + 1);                                /* i32x4.extmul_high_i16x8_s/u */
        for (i = 0; i < 8; i++) {                              /* the high half of each product */
            lanes[2 * i] = 4 * i + 2;
            lanes[2 * i + 1] = 4 * i + 3;
        }
        wsi_shuffle(s, lanes);
        wsi_store(s);
        return true;
    case WSI_PSHUFB:
        wfp_ptr(s, WFP_ARG(1));
        wsi_load(s, 2);
        wsi_load(s, 3);
        wsi_const_u32x4(s, 0x8f8f8f8f);                        /* bit 7 set -> index >= 16 -> 0 */
        wfp_simd(s, 0x4e);                                     /* v128.and */
        wfp_simd(s, 0x0e);                                     /* i8x16.swizzle */
        wsi_store(s);
        return true;
    case WSI_PSHUFD:                                           /* (d, s, imm) */
        for (i = 0; i < 4; i++) {
            wsi_lane32(lanes + 4 * i, 0, (imm >> (2 * i)) & 3);
        }
        goto unary_shuffle;
    case WSI_PSHUFLW:
    case WSI_PSHUFHW: {
        int base = e->kind == WSI_PSHUFHW ? 4 : 0;
        for (i = 0; i < 8; i++) {
            int w = i;
            if ((i & 4) == base) {
                w = base + ((imm >> (2 * (i & 3))) & 3);
            }
            lanes[2 * i] = 2 * w;
            lanes[2 * i + 1] = 2 * w + 1;
        }
        goto unary_shuffle;
    }
    unary_shuffle:
        wfp_ptr(s, WFP_ARG(0));
        wsi_load(s, 1);
        wsi_load(s, 1);
        wsi_shuffle(s, lanes);
        wsi_store(s);
        return true;
    case WSI_SHUFPS:                                           /* (d, v, s, imm) */
        wsi_lane32(lanes + 0, 0, imm & 3);
        wsi_lane32(lanes + 4, 0, (imm >> 2) & 3);
        wsi_lane32(lanes + 8, 1, (imm >> 4) & 3);
        wsi_lane32(lanes + 12, 1, (imm >> 6) & 3);
        goto binary_imm_shuffle;
    case WSI_SHUFPD:
        for (i = 0; i < 8; i++) {
            lanes[i] = (imm & 1) * 8 + i;
            lanes[8 + i] = 16 + ((imm >> 1) & 1) * 8 + i;
        }
        goto binary_imm_shuffle;
    binary_imm_shuffle:
        wfp_ptr(s, WFP_ARG(0));
        wsi_load(s, 1);
        wsi_load(s, 2);
        wsi_shuffle(s, lanes);
        wsi_store(s);
        return true;
    case WSI_CVTTPS2DQ:                                        /* (env, d, s) */
    case WSI_CVTPS2DQ:
    case WSI_CVTDQ2PS: {
        bool guard = e->kind != WSI_CVTTPS2DQ;                 /* rounding-mode dependent */
        const WasmFpInline *t = wasm32_fp_inline;
        if (guard && !t) {
            return false;
        }
        if (guard) {
            tcg_wasm_out8(s, 0x02); tcg_wasm_out8(s, 0x40);   /* block $done */
            tcg_wasm_out8(s, 0x02); tcg_wasm_out8(s, 0x40);   /* block $slow */
            wfp_ptr(s, WFP_ARG(0));
            tcg_wasm_out_op_loadstore(s, 0x2d, 0, t->round_off);   /* i32.load8_u: != nearest */
            bb_hint_next(0); tcg_wasm_out8(s, 0x0d); tcg_wasm_out8(s, 0);       /* br_if $slow */
        }
        wfp_ptr(s, WFP_ARG(1));
        wsi_load(s, 2);
        if (e->kind == WSI_CVTDQ2PS) {
            wfp_simd(s, 0xfa);                                 /* f32x4.convert_i32x4_s */
        } else {
            if (e->kind == WSI_CVTPS2DQ) {
                wfp_simd(s, 0x6a);                             /* f32x4.nearest (ties to even) */
            }
            wfp_simd(s, 0xf8);                                 /* i32x4.trunc_sat_f32x4_s */
            wsi_const_u32x4(s, 0x80000000u);                   /* integer indefinite */
            wsi_load(s, 2);
            wsi_const_u32x4(s, 0x4f000000u);                   /* 2^31 */
            wfp_simd(s, 0x43);                                 /* f32x4.lt: false for NaN, >= 2^31 */
            wfp_simd(s, 0x52);                                 /* v128.bitselect */
        }
        wsi_store(s);
        if (guard) {
            wfp_slow_call(s, func, info);
        }
        return true;
    }
    }
    return false;
}

/*
 * Bootbox regions, indirect jumps: helper_lookup_tb_ptr answered in place when the jump goes where
 * it went when the region was assembled. The test is tb_lookup()'s own fast path with the
 * predicted TB T as the candidate: this vCPU's jump cache entry for the pc still holds T for that
 * pc, and the CPU state that selects a TB (flags, cs_base - described by the target in
 * wasm32_tb_state) equals this TB's, which the assembler checked T shares. Then the helper would
 * return T's code address, so that constant is the result; anything else calls the helper.
 * Emitted disabled (the leading constant 0); bb_region_build enables and fills it in.
 * Returns true with an open `if..else`: the caller emits the helper call and the `end`.
 */
extern const void *helper_lookup_tb_ptr(CPUArchState *env);
static void bb_out_pad5(TCGContext *s)
{
    tcg_wasm_out8(s, 0x80); tcg_wasm_out8(s, 0x80); tcg_wasm_out8(s, 0x80); tcg_wasm_out8(s, 0x80);
    tcg_wasm_out8(s, 0x00);
}
static void bb_out_pad10(TCGContext *s)
{
    for (int i = 0; i < 9; i++) {
        tcg_wasm_out8(s, 0x80);
    }
    tcg_wasm_out8(s, 0x00);
}
static void bb_out_env_i32(TCGContext *s, int off, bool wide)
{
    tcg_wasm_out_op_global_get_r_i32(s, TCG_AREG0);
    if (off < 0) {
        tcg_wasm_out_op_i32_const(s, off);
        tcg_wasm_out_op_i32_add(s);
        off = 0;
    }
    if (wide) {
        tcg_wasm_out_op_i64_load(s, 0, off);
    } else {
        tcg_wasm_out_op_i32_load(s, 0, off);
    }
}
static bool tcg_wasm_out_lookup_inline(TCGContext *s, const tcg_insn_unit *func)
{
    const WasmTbState *d = wasm32_tb_state;
    const TranslationBlock *tb = s->gen_tb;

    bb_ind_pending = 0;
    if ((const void *)func != (const void *)helper_lookup_tb_ptr || wasm_region_ind < 2 ||
        !wasm_region_k || !wasm_tail_chain || !d || !tb || !(tb->cflags & CF_PCREL) ||
        (tb->flags & d->need_set) != d->need_set || (tb->flags & d->need_clr)) {
        return false;          /* the jump stays in the same kind of code: its target qualifies too */
    }
    struct bb_rpatch *r = bb_rpatch_new(BB_RPATCH_IND);
    if (bb_rpatch_overflow) {
        return false;
    }
    bb_ind_pending = bb_rpatch_n;      /* 1 + index */

    tcg_wasm_out8(s, 0x41);                                    /* i32.const 0|1: enabled */
    r->off = cur_sub_buf_off_rel();
    tcg_wasm_out8(s, 0x00);
    tcg_wasm_out_op_if_ret_i32(s);
    env_cached = false;                /* the env local is (re)loaded inside this arm only */
    /* pc == T's pc */
    bb_out_env_i32(s, d->pc_off, true);
    tcg_wasm_out8(s, 0x42);                                    /* i64.const */
    r->off2 = cur_sub_buf_off_rel();
    bb_out_pad10(s);
    tcg_wasm_out_op_i64_eq(s);
    /* jc = cpu->tb_jmp_cache; jc->array[hash(pc)].tb == T */
    bb_out_env_i32(s, d->jc_off, false);
    tcg_wasm_out8(s, 0x41);                                    /* i32.const entry offset */
    r->off4 = cur_sub_buf_off_rel();
    bb_out_pad5(s);
    tcg_wasm_out_op_i32_add(s);
    tcg_wasm_out_op_local_tee(s, TMP32_LOCAL_0_IDX);
    tcg_wasm_out_op_i32_load(s, 0, 0);
    tcg_wasm_out8(s, 0x41);                                    /* i32.const T */
    r->off5 = cur_sub_buf_off_rel();
    bb_out_pad5(s);
    tcg_wasm_out_op_i32_eq(s);
    tcg_wasm_out_op_i32_and(s);
    /* jc->array[hash(pc)].pc == pc */
    tcg_wasm_out_op_local_get(s, TMP32_LOCAL_0_IDX);
    tcg_wasm_out_op_i64_load(s, 0, 8);
    tcg_wasm_out8(s, 0x42);
    r->off3 = cur_sub_buf_off_rel();
    bb_out_pad10(s);
    tcg_wasm_out_op_i64_eq(s);
    tcg_wasm_out_op_i32_and(s);
    /* the flags cpu_get_tb_cpu_state() would compute == this TB's */
    for (int i = 0; i < d->nterm; i++) {
        bb_out_env_i32(s, d->term[i].off, false);
        if (d->term[i].mask != 0xffffffffu) {
            tcg_wasm_out_op_i32_const(s, (int32_t)d->term[i].mask);
            tcg_wasm_out_op_i32_and(s);
        }
        if (d->term[i].shift) {
            tcg_wasm_out_op_i32_const(s, d->term[i].shift);
            tcg_wasm_out_op_i32_shl(s);
        }
        if (i) {
            tcg_wasm_out_op_i32_or(s);
        }
    }
    tcg_wasm_out8(s, 0x41);                                    /* i32.const T's flags */
    r->off7 = cur_sub_buf_off_rel();
    bb_out_pad5(s);
    tcg_wasm_out_op_i32_eq(s);
    tcg_wasm_out_op_i32_and(s);
    if (d->cs_off >= 0) {
        bb_out_env_i32(s, d->cs_off, true);
        if (d->cs_mask != ~(uint64_t)0) {
            tcg_wasm_out_op_i64_const(s, (int64_t)d->cs_mask);
            tcg_wasm_out_op_i64_and(s);
        }
        if (d->cs2_off >= 0) {
            bb_out_env_i32(s, d->cs2_off, false);
            tcg_wasm_out_op_i64_extend_i32_u(s);
            tcg_wasm_out_op_i64_const(s, d->cs2_shift);
            tcg_wasm_out_op_i64_shl(s);
            tcg_wasm_out_op_i64_or(s);
        }
        tcg_wasm_out8(s, 0x42);                                /* i64.const T's cs_base */
        r->off8 = cur_sub_buf_off_rel();
        bb_out_pad10(s);
        tcg_wasm_out_op_i64_eq(s);
        tcg_wasm_out_op_i32_and(s);
    }
    tcg_wasm_out_op_else(s);
    tcg_wasm_out_op_i32_const(s, 0);
    tcg_wasm_out_op_end(s);
    env_cached = false;

    tcg_wasm_out_op_if_noret(s);
    tcg_wasm_out8(s, 0x41);                                    /* i32.const T's code address */
    r->off6 = cur_sub_buf_off_rel();
    bb_out_pad5(s);
    tcg_wasm_out_op_i64_extend_i32_s(s);
    tcg_wasm_out_op_global_set_r(s, TCG_REG_R0);
    tcg_wasm_out_op_else(s);
    env_cached = false;
    return true;
}

/*
 * Bootbox: helper_lookup_tb_ptr's own fast path, in place, for any target of an indirect jump (the
 * prediction above only knows one). A return or a call through a table of functions goes to many
 * places, so those sites called the helper every time: glmark2 through the GPU bridge spent 20% of
 * its vCPU there (JIT-dump profile, Dec 2026). The test is tb_lookup()'s: this vCPU's jump-cache
 * entry for the pc holds a TB for that pc whose cs_base, flags and cflags are the ones
 * cpu_get_tb_cpu_state()/curr_cflags() give now - cflags being this TB's own, which is why only a
 * TB with plain cflags does it. Anything else calls the helper. (/bootbox-tune jcinl=0 = off.)
 * Returns true with an open `if..else`: the caller emits the helper call and the `end`.
 */
extern int wasm_jc_inline;
void bb_jc_params(int *shift, uint32_t *page_mask, uint32_t *addr_mask, int *array_off);
static bool tcg_wasm_out_lookup_jc(TCGContext *s, const tcg_insn_unit *func)
{
    const WasmTbState *d = wasm32_tb_state;
    const TranslationBlock *tb = s->gen_tb;
    int shift, aoff;
    uint32_t pmask, amask;

    if ((const void *)func != (const void *)helper_lookup_tb_ptr || !wasm_jc_inline || !d || !tb ||
        !(tb->cflags & CF_PCREL) || (tb->cflags & ~(CF_PCREL | CF_PARALLEL | CF_CLUSTER_MASK)) ||
        (tb->flags & d->need_set) != d->need_set || (tb->flags & d->need_clr)) {
        return false;
    }
    bb_jc_params(&shift, &pmask, &amask, &aoff);
    env_cached = false;
    /* TMP64_0 = pc; TMP64_1 = pc ^ (pc >> shift) */
    bb_out_env_i32(s, d->pc_off, true);
    tcg_wasm_out_op_local_tee(s, TMP64_0_IDX);
    tcg_wasm_out_op_local_get(s, TMP64_0_IDX);
    tcg_wasm_out_op_i64_const(s, shift);
    tcg_wasm_out_op_i64_shr_u(s);
    tcg_wasm_out_op_i64_xor(s);
    tcg_wasm_out_op_local_set(s, TMP64_1_IDX);
    /* TMP32_0 = &jc->array[hash] */
    bb_out_env_i32(s, d->jc_off, false);
    tcg_wasm_out_op_local_get(s, TMP64_1_IDX);
    tcg_wasm_out_op_i64_const(s, shift);
    tcg_wasm_out_op_i64_shr_u(s);
    tcg_wasm_out_op_i64_const(s, pmask);
    tcg_wasm_out_op_i64_and(s);
    tcg_wasm_out_op_local_get(s, TMP64_1_IDX);
    tcg_wasm_out_op_i64_const(s, amask);
    tcg_wasm_out_op_i64_and(s);
    tcg_wasm_out_op_i64_or(s);
    tcg_wasm_out_op_i32_wrap_i64(s);
    tcg_wasm_out_op_i32_const(s, 4);
    tcg_wasm_out_op_i32_shl(s);
    tcg_wasm_out_op_i32_add(s);
    tcg_wasm_out_op_local_tee(s, TMP32_LOCAL_0_IDX);
    /* entry.pc == pc */
    tcg_wasm_out_op_i64_load(s, 0, aoff + 8);
    tcg_wasm_out_op_local_get(s, TMP64_0_IDX);
    tcg_wasm_out_op_i64_eq(s);
    /* TMP32_0 = entry.tb, not NULL (a NULL only reads low memory below; the result is discarded) */
    tcg_wasm_out_op_local_get(s, TMP32_LOCAL_0_IDX);
    tcg_wasm_out_op_i32_load(s, 0, aoff);
    tcg_wasm_out_op_local_tee(s, TMP32_LOCAL_0_IDX);
    tcg_wasm_out_op_i32_const(s, 0);
    tcg_wasm_out_op_i32_ne(s);
    tcg_wasm_out_op_i32_and(s);
    /* tb->cflags == this TB's (an invalidated TB has CF_INVALID set) */
    tcg_wasm_out_op_local_get(s, TMP32_LOCAL_0_IDX);
    tcg_wasm_out_op_i32_load(s, 0, offsetof(TranslationBlock, cflags));
    tcg_wasm_out_op_i32_const(s, (int32_t)tb->cflags);
    tcg_wasm_out_op_i32_eq(s);
    tcg_wasm_out_op_i32_and(s);
    /* tb->flags == the flags cpu_get_tb_cpu_state() would compute */
    tcg_wasm_out_op_local_get(s, TMP32_LOCAL_0_IDX);
    tcg_wasm_out_op_i32_load(s, 0, offsetof(TranslationBlock, flags));
    for (int i = 0; i < d->nterm; i++) {
        bb_out_env_i32(s, d->term[i].off, false);
        if (d->term[i].mask != 0xffffffffu) {
            tcg_wasm_out_op_i32_const(s, (int32_t)d->term[i].mask);
            tcg_wasm_out_op_i32_and(s);
        }
        if (d->term[i].shift) {
            tcg_wasm_out_op_i32_const(s, d->term[i].shift);
            tcg_wasm_out_op_i32_shl(s);
        }
        if (i) {
            tcg_wasm_out_op_i32_or(s);
        }
    }
    tcg_wasm_out_op_i32_eq(s);
    tcg_wasm_out_op_i32_and(s);
    /* tb->cs_base == the cs_base it would compute */
    tcg_wasm_out_op_local_get(s, TMP32_LOCAL_0_IDX);
    tcg_wasm_out_op_i64_load(s, 0, offsetof(TranslationBlock, cs_base));
    if (d->cs_off >= 0) {
        bb_out_env_i32(s, d->cs_off, true);
        if (d->cs_mask != ~(uint64_t)0) {
            tcg_wasm_out_op_i64_const(s, (int64_t)d->cs_mask);
            tcg_wasm_out_op_i64_and(s);
        }
        if (d->cs2_off >= 0) {
            bb_out_env_i32(s, d->cs2_off, false);
            tcg_wasm_out_op_i64_extend_i32_u(s);
            tcg_wasm_out_op_i64_const(s, d->cs2_shift);
            tcg_wasm_out_op_i64_shl(s);
            tcg_wasm_out_op_i64_or(s);
        }
        tcg_wasm_out_op_i64_eq(s);
    } else {
        tcg_wasm_out_op_i64_eqz(s);
    }
    tcg_wasm_out_op_i32_and(s);

    tcg_wasm_out_op_if_noret(s);
    tcg_wasm_out_op_local_get(s, TMP32_LOCAL_0_IDX);
    tcg_wasm_out_op_i32_load(s, 0, offsetof(TranslationBlock, tc.ptr));
    tcg_wasm_out_op_i64_extend_i32_s(s);
    tcg_wasm_out_op_global_set_r(s, TCG_REG_R0);
    tcg_wasm_out_op_else(s);
    env_cached = false;
    return true;
}

/*
 * x86: a block that needs the carry of flags set in an earlier block (inc and dec keep it) calls
 * helper_cc_compute_c(dst, src, src2, cc_op). The usual cases in place, target/i386/cpu.h CCOp:
 * 16/17 a 32/64-bit compare or subtraction: dst + src <u src; 26..33 inc, dec: src.
 * Leaves an open `else` for the call. Returns the number of `end`s the caller has to emit.
 */
static int tcg_wasm_out_cc_c_inline(TCGContext *s, const TCGHelperInfo *info)
{
    TCGReg dst = REG_INDEX_IARG_BASE, src = dst + 1, op = dst + 3;

    if (!info->name || strcmp(info->name, "cc_compute_c")) {
        return 0;
    }
    for (int i = 0; i < 3; i++) {
        tcg_wasm_out_op_global_get_r(s, op);
        tcg_wasm_out_op_i32_wrap_i64(s);
        tcg_wasm_out_op_i32_const(s, i == 0 ? 16 : i == 1 ? 17 : 26);
        if (i < 2) {
            tcg_wasm_out_op_i32_eq(s);
        } else {
            tcg_wasm_out8(s, 0x6b);                            /* i32.sub */
            tcg_wasm_out_op_i32_const(s, 8);
            tcg_wasm_out8(s, 0x49);                            /* i32.lt_u */
        }
        tcg_wasm_out_op_if_noret(s);
        if (i == 2) {
            tcg_wasm_out_op_global_get_r(s, src);
        } else {
            tcg_wasm_out_op_global_get_r(s, dst);
            tcg_wasm_out_op_global_get_r(s, src);
            tcg_wasm_out_op_i64_add(s);
            if (i == 0) {
                tcg_wasm_out_op_i32_wrap_i64(s);
            }
            tcg_wasm_out_op_global_get_r(s, src);
            if (i == 0) {
                tcg_wasm_out_op_i32_wrap_i64(s);
                tcg_wasm_out8(s, 0x49);                        /* i32.lt_u */
            } else {
                tcg_wasm_out_op_i64_lt_u(s);
            }
            tcg_wasm_out_op_i64_extend_i32_u(s);
        }
        tcg_wasm_out_op_global_set_r(s, TCG_REG_R0);
        tcg_wasm_out_op_else(s);
    }
    env_cached = false;
    return 3;
}

/*
 * x86 div/idiv r32 in place (translate.c gen_div_fast leaves the plain helper call): straight-line code,
 * so the TB keeps no resume point and the registers cached by gcache stay right. What the division
 * cannot do - a zero divisor, a quotient that does not fit, for idiv also a divisor of -1 - leaves to
 * the interpreter at this very op, which calls the helper (lddeopt). RAX and RDX are env.regs[0] and [2].
 */
extern int bb_div_inline;            /* tcg/wasm32.c */
static void tcg_wasm_out_ld_deopt(TCGContext *s);
static bool tcg_wasm_out_div_inline(TCGContext *s, const TCGHelperInfo *info)
{
    /* scratch: only R0 and R1 are free here (tcg_target_call_clobber_regs), the others may hold live values */
    TCGReg den = REG_INDEX_IARG_BASE + 1, ax = TCG_REG_R0, dx = TCG_REG_R1;
    bool sgn;

    if (!info->name || !bb_ld_deopt || !bb_div_inline || !wasm_reg_locals ||
        (strcmp(info->name, "divl_EAX") && strcmp(info->name, "idivl_EAX"))) {
        return false;
    }
    sgn = info->name[0] == 'i';
    tcg_wasm_out_ld(s, TCG_TYPE_I64, ax, TCG_AREG0, 0);
    tcg_wasm_out_ld(s, TCG_TYPE_I64, dx, TCG_AREG0, 16);
    /* TMP64_0 = EDX:EAX, TMP64_1 = divisor */
    tcg_wasm_out_op_global_get_r(s, dx);
    tcg_wasm_out_op_i64_const(s, 32);
    tcg_wasm_out_op_i64_shl(s);
    tcg_wasm_out_op_global_get_r(s, ax);
    tcg_wasm_out_op_i32_wrap_i64(s);
    tcg_wasm_out_op_i64_extend_i32_u(s);
    tcg_wasm_out_op_i64_or(s);
    tcg_wasm_out_op_local_set(s, TMP64_0_IDX);
    tcg_wasm_out_op_global_get_r(s, den);
    tcg_wasm_out_op_i32_wrap_i64(s);
    if (sgn) {
        tcg_wasm_out_op_i64_extend_i32_s(s);
    } else {
        tcg_wasm_out_op_i64_extend_i32_u(s);
    }
    tcg_wasm_out_op_local_set(s, TMP64_1_IDX);
    if (sgn) {
        tcg_wasm_out_op_local_get(s, TMP64_0_IDX);
        tcg_wasm_out_op_i32_wrap_i64(s);
        tcg_wasm_out_op_i64_extend_i32_s(s);
        tcg_wasm_out_op_local_get(s, TMP64_0_IDX);
        tcg_wasm_out8(s, 0x52);                                /* i64.ne */
        tcg_wasm_out_op_local_get(s, TMP64_1_IDX);
        tcg_wasm_out_op_i64_const(s, 1);
        tcg_wasm_out_op_i64_add(s);
        tcg_wasm_out_op_i64_const(s, 1);
        tcg_wasm_out_op_i64_le_u(s);
        tcg_wasm_out_op_i32_or(s);
    } else {
        tcg_wasm_out_op_global_get_r(s, dx);
        tcg_wasm_out_op_i32_wrap_i64(s);
        tcg_wasm_out_op_global_get_r(s, den);
        tcg_wasm_out_op_i32_wrap_i64(s);
        tcg_wasm_out8(s, 0x4f);                                /* i32.ge_u */
    }
    tcg_wasm_out_op_if_hint(s, 0);
    tcg_wasm_out_ld_deopt(s);
    tcg_wasm_out_op_end(s);
    env_cached = false;
    /* TMP64_2 = quotient */
    tcg_wasm_out_op_local_get(s, TMP64_0_IDX);
    tcg_wasm_out_op_local_get(s, TMP64_1_IDX);
    if (sgn) {
        tcg_wasm_out_op_i64_div_s(s);
    } else {
        tcg_wasm_out_op_i64_div_u(s);
    }
    tcg_wasm_out_op_local_set(s, TMP64_2_IDX);
    tcg_wasm_out_op_local_get(s, TMP64_2_IDX);
    tcg_wasm_out_op_i32_wrap_i64(s);
    tcg_wasm_out_op_i64_extend_i32_u(s);
    tcg_wasm_out_op_global_set_r(s, ax);
    tcg_wasm_out_op_local_get(s, TMP64_0_IDX);
    tcg_wasm_out_op_local_get(s, TMP64_2_IDX);
    tcg_wasm_out_op_local_get(s, TMP64_1_IDX);
    tcg_wasm_out8(s, 0x7e);                                    /* i64.mul */
    tcg_wasm_out8(s, 0x7d);                                    /* i64.sub */
    tcg_wasm_out_op_i32_wrap_i64(s);
    tcg_wasm_out_op_i64_extend_i32_u(s);
    tcg_wasm_out_op_global_set_r(s, dx);
    tcg_wasm_out_st(s, TCG_TYPE_I64, ax, TCG_AREG0, 0);
    gc_stored(s, 0, 8, ax);
    tcg_wasm_out_st(s, TCG_TYPE_I64, dx, TCG_AREG0, 16);
    gc_stored(s, 16, 8, dx);
    return true;
}

static void tcg_wasm_out_call(TCGContext *s, const tcg_insn_unit *func,
                         const TCGHelperInfo *info)
{
    if (tcg_wasm_out_div_inline(s, info)) {
        return;
    }
    if (!(info->flags & TCG_CALL_NO_READ_GLOBALS)) {
        gc_exact(false);
    }
    bool xc = wxc_on();
    if (xc) {
        wxc_call_args();
        wxc_call_handled = false;
    }
    bool wglob = bb_gcache == 1 && !(info->flags & (TCG_CALL_NO_WRITE_GLOBALS | TCG_CALL_NO_READ_GLOBALS));
    gc_stale |= wglob;
    if (tcg_wasm_out_fp_inline(s, func, info) || tcg_wasm_out_simd_inline(s, func, info)) {
        if (xc && !wxc_call_handled) {
            wxc_after_generic_inline();
        }
        if (wglob) {
            gc_dirty(s);
        }
        return;
    }
    if (!(info->flags & TCG_CALL_NO_SIDE_EFFECTS)) {
        gc_tstale = true;           /* a real helper: it may flush or grow a lookup table */
        te_reset();
    }
    /* xmmcache: a real helper may write anything in env - unless it has no side effects */
    if (xc && !(wasm_reg_locals && (info->flags & TCG_CALL_NO_SIDE_EFFECTS))) {
        wxc_reset();
    }

    // set return position
    tcg_wasm_out_ctx_i32_load(s, HELPER_RET_TB_PTR_OFF);
    tcg_wasm_out_op_i32_const(s, (int32_t)((intptr_t)s->code_ptr + bb_code_bias));

    tcg_wasm_out_op_i32_store(s, 0, 0);

    int func_idx = get_wasm_helper_idx(s, (int)func);
    if (func_idx < 0) {
        func_idx = wasm_register_helper_alloc_num(s);
        tcg_debug_assert(func >= 0);
        wasm_register_helper(s, func_idx, (int)func);
        gen_func_type(s, info);
    }

    /*
     * Bootbox: a helper without side effects (lookup_tb_ptr on every indirect jump, the lazy-flags
     * cc_compute_*, ...) cannot reach device I/O, so it can never unwind: call it in place, without
     * the resume block, unwinding flag and register spill that a resumable call needs.
     */
    if (wasm_reg_locals && (info->flags & TCG_CALL_NO_SIDE_EFFECTS)) {
        bool pred = tcg_wasm_out_lookup_inline(s, func);
        bool jc = tcg_wasm_out_lookup_jc(s, func);
        int cc = tcg_wasm_out_cc_c_inline(s, info);
        gen_func_wrapper_code(s, func, info, func_idx);
        while (cc--) {
            tcg_wasm_out_op_end(s);
        }
        if (jc) {
            tcg_wasm_out_op_end(s);
        }
        if (pred) {
            tcg_wasm_out_op_end(s);
        }
        env_cached = false;
        if (wglob) {
            gc_dirty(s);
        }
        return;
    }

    int target_block_idx = wasm_block_current_idx(s) + 1;
    tb_resumes = true;
    te_reset();                     /* the locals are fresh when the code is resumed there */
    tcg_wasm_out_op_i64_const(s, target_block_idx);
    tcg_wasm_out_op_global_set(s, BLOCK_PTR_IDX);   /* resume point */
    tcg_wasm_out_op_end(s); // close if of this block (rewind skips this)
    env_cached = false;

    int block_idx = wasm_alloc_block_idx(s);
    tcg_wasm_out_bp_get(s);
    tcg_wasm_out_op_i64_const(s, block_idx);
    tcg_wasm_out_op_i64_le_u(s);
    tcg_wasm_out_op_if_noret(s);
    tcg_wasm_out_ctx_i32_store_const(s, UNWINDING_OFF, 0);
    tcg_wasm_out_spill_regs(s);
    gen_func_wrapper_code(s, func, info, func_idx);

    tcg_wasm_out_op_i32_const(s, 1);
    tcg_wasm_out_ctx_i32_load(s, UNWINDING_OFF);
    tcg_wasm_out_op_i32_eq(s);
    tcg_wasm_out_op_if_hint(s, 0);
    tcg_wasm_out_op_i32_const(s, 0);
    tcg_wasm_out_op_return(s);
    tcg_wasm_out_op_end(s);
    gc_dirty(s);
}

/*
 * Bootbox lddeopt: a guest memory access whose TLB lookup misses (or needs the slow path: MMIO, a
 * not-dirty page, an unaligned access) no longer calls the helper from compiled code. It stores the
 * registers written so far into the thread's TCI register file, names the access's own TCI op in
 * ctx->deopt_ptr and returns 0; the dispatcher lets the interpreter run that op and the rest of the
 * TB. The helper can then never unwind out of compiled code here, so the access needs no resume
 * block: no block split, no block-pointer test and no resume-point store on the hit path.
 */
__thread const void *bb_ldst_op_ptr;    /* the TCI op of the qemu_ld/st or call being emitted */

static void tcg_wasm_out_ld_deopt(TCGContext *s)
{
    uint32_t m = regs_written;
    gc_exact(true);
    tcg_wasm_out_ctx_i32_load(s, REGS_PTR_OFF);
    tcg_wasm_out_op_local_set(s, TMP32_LOCAL_0_IDX);
    for (int r = 0; r < TCG_TARGET_NB_REGS; r++) {
        int i = tcg_target_reg_index[r];
        if (r == TCG_AREG0 || r == TCG_REG_CALL_STACK || !(m & (1u << i))) {
            continue;                   /* the interpreter sets env and the stack register itself */
        }
        tcg_wasm_out_op_local_get(s, TMP32_LOCAL_0_IDX);
        tcg_wasm_out_op_local_get(s, REG_LOCAL_BASE + i);
        tcg_wasm_out_op_i64_store(s, 0, 8 * r);
    }
    tcg_wasm_out_ctx_i32_store_const(s, DEOPT_PTR_OFF, (int32_t)((intptr_t)bb_ldst_op_ptr + bb_code_bias));
    tcg_wasm_out_ctx_i32_store_const(s, DO_INIT_OFF, 1);    /* the next compiled TB is a fresh entry, not a resume */
    tcg_wasm_out_op_i32_const(s, 0);
    tcg_wasm_out_op_return(s);
}

void tb_target_set_jmp_target(const TranslationBlock *tb, int n,
                              uintptr_t jmp_rx, uintptr_t jmp_rw)
{
    /* Always indirect, nothing to do */
}

/*
 * tereuse (/bootbox-tune tereuse=0 turns it off): accesses through the same base register mostly stay in
 * one page (a stack frame, the fields of an object), but each looked its page up again: 14 instructions,
 * four of them loads. Locals remember, for the last two base registers used, the entry, its page and its
 * addend. The next access through such a register is in that page if address - page <= 4096 - size, which
 * also turns down one that runs into the next page; anything else does the full lookup.
 * Only this vCPU changes its entries, in helpers and in lookups that miss: neither happens without
 * leaving the code or ending the reuse, and so does a label. The one exception is the tag for writes: another
 * vCPU marks it when it translates code from the page (tlb_reset_dirty), so a write reads the tag again.
 */
int bb_te_reuse = 1;
uint32_t bb_te_stats[3] __attribute__((used)) = { 0x54455253 };    /* [1] lookups, [2] with a remembered entry */
#define TE_LOCAL0 25
#define TE_ENTRY(i) (TE_LOCAL0 + 3 * (i))
#define TE_PAGE(i) (TE_LOCAL0 + 3 * (i) + 1)
#define TE_ADDEND(i) (TE_LOCAL0 + 3 * (i) + 2)
static __thread int te_key[2];          /* base register + 1 of each remembered entry, 0: none */
static __thread bool te_read[2];        /* its tag for reads is known to be the clean page */
static __thread int te_last;
static void te_reset(void)
{
    te_key[0] = te_key[1] = 0;
}

/* the base register of the address of the current op: 1 + its index, or 0 */
static int te_base(TCGContext *s, TCGTemp *a)
{
    TCGOp *op = (TCGOp *)te_op;
    for (int n = 0; n < 24 && op; n++) {
        if (a->kind == TEMP_GLOBAL) {
            return temp_idx(a) + 1;
        }
        if (a->kind != TEMP_EBB) {
            return 0;
        }
        op = QTAILQ_PREV(op, link);
        if (!op || op->opc == INDEX_op_set_label) {
            return 0;
        }
        int no = op->opc == INDEX_op_call ? TCGOP_CALLO(op) : tcg_op_defs[op->opc].nb_oargs;
        for (int i = 0; i < no; i++) {
            if (arg_temp(op->args[i]) != a) {
                continue;
            }
            if (op->opc == INDEX_op_mov_i64 ||
                (op->opc == INDEX_op_add_i64 && arg_temp(op->args[2])->kind == TEMP_CONST)) {
                a = arg_temp(op->args[1]);
                break;
            }
            return 0;
        }
    }
    return 0;
}

/* the load of a lookup table's mask (which = 0) or address (1) is about to be emitted, 8 bytes read */
static void gc_tlb_load(TCGContext *s, int mem_index, int which, int env_off)
{
    if (!gc_on || gc_stale || gc_tstale || !bb_ld_deopt || mem_index >= 16) {
        return;
    }
    if (!gc_tlb[mem_index][which]) {
        if (bb_gc_n >= GC_MAX) {
            return;
        }
        bb_gc_off[bb_gc_n++] = (uint32_t)(env_off + GC_BIAS) | 0x80000000u;
        gc_tlb[mem_index][which] = bb_gc_n;
    }
    gc_new(gc_tlb[mem_index][which] - 1, 0)->len = 3;      /* i64.load align 0, offset 0 */
}

static uint8_t tcg_wasm_out_tlb_load(TCGContext *s, TCGReg addr, MemOpIdx oi, bool is_ld)
{
    MemOp opc = get_memop(oi);
    TCGAtomAlign aa;
    unsigned a_mask;

    aa = atom_and_align_for_opc(s, opc, MO_ATOM_IFALIGN, false);
    a_mask = (1u << aa.align) - 1;

    unsigned s_bits = opc & MO_SIZE;
    unsigned s_mask = (1u << s_bits) - 1;
    tcg_target_long compare_mask;
    int mem_index = get_mmuidx(oi);
    int fast_ofs = tlb_mask_table_ofs(s, mem_index);
    int mask_ofs = fast_ofs + offsetof(CPUTLBDescFast, mask);
    int table_ofs = fast_ofs + offsetof(CPUTLBDescFast, table);
    int add_off = offsetof(CPUTLBEntry, addend);
    int te = -1;
    bool known = false;

    if (bb_te_reuse && bb_ld_deopt && wasm_reg_locals && te_op) {
        int key = te_base(s, arg_temp(te_op->args[te_op->opc == INDEX_op_bb_ld128_env ||
                                                  te_op->opc == INDEX_op_bb_st128_env ? 0 : 1]));
        if (key) {
            key |= mem_index << 16;
            te = te_key[0] == key ? 0 : te_key[1] == key ? 1 : -1;
            known = te >= 0;
            te = known ? te : !te_last;
            te_key[te] = key;
            te_read[te] &= known;
            te_last = te;
            bb_te_stats[2] += known;
        }
        bb_te_stats[1]++;
    }
    if (known) {
        /* miss = address - page > 4096 - size, or not aligned as it has to be, or the entry was marked */
        tcg_wasm_out_op_global_get_r(s, addr);
        tcg_wasm_out_op_local_get(s, TE_PAGE(te));
        tcg_wasm_out_op_i64_sub(s);
        tcg_wasm_out_op_i64_const(s, ~s->page_mask - s_mask);
        tcg_wasm_out8(s, 0x56);                                /* i64.gt_u */
        if (a_mask) {
            tcg_wasm_out_op_global_get_r(s, addr);
            tcg_wasm_out_op_i64_const(s, a_mask);
            tcg_wasm_out_op_i64_and(s);
            tcg_wasm_out_op_i64_const(s, 0);
            tcg_wasm_out8(s, 0x52);                            /* i64.ne */
            tcg_wasm_out_op_i32_or(s);
        }
        if (!is_ld || !te_read[te]) {
            tcg_wasm_out_op_local_get(s, TE_ENTRY(te));
            tcg_wasm_out_op_i32_wrap_i64(s);
            tcg_wasm_out_op_i64_load(s, 0, is_ld ? offsetof(CPUTLBEntry, addr_read) : offsetof(CPUTLBEntry, addr_write));
            tcg_wasm_out_op_local_get(s, TE_PAGE(te));
            tcg_wasm_out8(s, 0x52);                            /* i64.ne */
            tcg_wasm_out_op_i32_or(s);
        }
        tcg_wasm_out_op_if_hint(s, 0);
    }

    tcg_wasm_out_op_global_get_r(s, addr);
    tcg_wasm_out_op_i64_const(s, s->page_bits - CPU_TLB_ENTRY_BITS);
    tcg_wasm_out_op_i64_shr_u(s);
    
    tcg_wasm_out_op_global_get_r_i32(s, TCG_AREG0);
    int off = mask_ofs;
    if ((int64_t)off < 0) {
        tcg_wasm_out_op_i32_const(s, (int64_t)off);
        tcg_wasm_out_op_i32_add(s);
        off = 0;
    }
    if (off == 0) {
        gc_tlb_load(s, mem_index, 0, mask_ofs);
    }
    tcg_wasm_out_op_i64_load(s, 0, (uint64_t)off);
    tcg_wasm_out_op_local_set(s, TMP64_2_IDX);

    tcg_wasm_out_op_local_get(s, TMP64_2_IDX);

    tcg_wasm_out_op_i64_and(s);

    tcg_wasm_out_op_global_get_r_i32(s, TCG_AREG0);
    off = table_ofs;
    if ((int64_t)off < 0) {
        tcg_wasm_out_op_i32_const(s, (int64_t)off);
        tcg_wasm_out_op_i32_add(s);
        off = 0;
    }
    if (off == 0) {
        gc_tlb_load(s, mem_index, 1, table_ofs);
    }
    tcg_wasm_out_op_i64_load(s, 0, (uint64_t)off);
    tcg_wasm_out_op_i64_add(s);
    
    tcg_wasm_out_op_i32_wrap_i64(s);
    tcg_wasm_out_op_local_tee(s, TMP32_LOCAL_0_IDX);
    if (te >= 0) {
        tcg_wasm_out_op_i64_extend_i32_u(s);
        tcg_wasm_out_op_local_set(s, TE_ENTRY(te));
        tcg_wasm_out_op_local_get(s, TMP32_LOCAL_0_IDX);
    }

    off = is_ld ? offsetof(CPUTLBEntry, addr_read)
        : offsetof(CPUTLBEntry, addr_write);
    if ((int64_t)off < 0) {
        tcg_wasm_out_op_i32_const(s, (int64_t)off);
        tcg_wasm_out_op_i32_add(s);
        off = 0;
    }
    tcg_wasm_out_op_i64_load(s, 0, (uint64_t)off);
    if (te >= 0) {
        /* the page: a tag that matches is the page, and the alignment bits when there are any to match */
        tcg_wasm_out_op_local_tee(s, TE_PAGE(te));
    }

    tcg_wasm_out_op_global_get_r(s, addr);
    if (a_mask < s_mask) {
        tcg_wasm_out_op_i64_const(s, s_mask - a_mask);
        tcg_wasm_out_op_i64_add(s);
    }
    compare_mask = (uint64_t)s->page_mask | a_mask;
    tcg_wasm_out_op_i64_const(s, compare_mask);
    tcg_wasm_out_op_i64_and(s);

    tcg_wasm_out_op_i64_eq(s);

    if (known) {
        if (!is_ld && te_read[te]) {
            /* reads after this one go by the page alone */
            tcg_wasm_out_op_local_get(s, TMP32_LOCAL_0_IDX);
            tcg_wasm_out_op_i64_load(s, 0, offsetof(CPUTLBEntry, addr_read));
            tcg_wasm_out_op_local_get(s, TE_PAGE(te));
            tcg_wasm_out_op_i64_eq(s);
            tcg_wasm_out_op_i32_and(s);
        }
        te_read[te] |= is_ld;
        tcg_wasm_out_op_i32_eqz(s);
        tcg_wasm_out_op_if_hint(s, 0);
        tcg_wasm_out_ld_deopt(s);
        tcg_wasm_out_op_end(s);
        tcg_wasm_out_op_local_get(s, TE_ENTRY(te));
        tcg_wasm_out_op_i32_wrap_i64(s);
        tcg_wasm_out_op_i32_load(s, 0, add_off);
        tcg_wasm_out_op_i64_extend_i32_u(s);
        tcg_wasm_out_op_local_set(s, TE_ADDEND(te));
        tcg_wasm_out_op_end(s);
        env_cached = false;
        tcg_wasm_out_op_local_get(s, TE_ADDEND(te));
        tcg_wasm_out_op_global_get_r(s, addr);
        tcg_wasm_out_op_i64_add(s);
        tcg_wasm_out_op_local_set(s, TMP64_0_IDX);
        return TMP64_0_IDX;
    }

    if (bb_ld_deopt && wasm_reg_locals) {
        /* miss: leave compiled code (cold); hit: base = entry->addend + addr, no second test */
        tcg_wasm_out_op_local_get(s, TMP32_LOCAL_0_IDX);
        off = add_off;
        if ((int64_t)off < 0) {
            tcg_wasm_out_op_i32_const(s, (int64_t)off);
            tcg_wasm_out_op_i32_add(s);
            off = 0;
        }
        tcg_wasm_out_op_i32_load(s, 0, (uint64_t)off);
        tcg_wasm_out_op_i64_extend_i32_u(s);
        if (te >= 0) {
            tcg_wasm_out_op_local_tee(s, TE_ADDEND(te));
            te_read[te] = is_ld;
        }
        tcg_wasm_out_op_global_get_r(s, addr);
        tcg_wasm_out_op_i64_add(s);
        tcg_wasm_out_op_local_set(s, TMP64_0_IDX);
        tcg_wasm_out_op_i32_eqz(s);
        tcg_wasm_out_op_if_hint(s, 0);
        tcg_wasm_out_ld_deopt(s);
        tcg_wasm_out_op_end(s);
        return TMP64_0_IDX;
    }

    tcg_wasm_out_op_i64_const(s, 0);
    tcg_wasm_out_op_local_set(s, TMP64_0_IDX);
    
    tcg_wasm_out_op_if_noret(s);
    tcg_wasm_out_op_local_get(s, TMP32_LOCAL_0_IDX);
    off = add_off;
    if ((int64_t)off < 0) {
        tcg_wasm_out_op_i32_const(s, (int64_t)off);
        tcg_wasm_out_op_i32_add(s);
        off = 0;
    }
    tcg_wasm_out_op_i32_load(s, 0, (uint64_t)off);
    tcg_wasm_out_op_i64_extend_i32_u(s);
    tcg_wasm_out_op_global_get_r(s, addr);
    tcg_wasm_out_op_i64_add(s);
    tcg_wasm_out_op_local_set(s, TMP64_0_IDX);
    
    tcg_wasm_out_op_end(s);
    
    
    return TMP64_0_IDX;
}

static void tcg_wasm_out_qemu_ld_direct(TCGContext *s, TCGReg r, uint8_t base, MemOp opc)
{
    /* Byte swapping is left to middle-end expansion. */
    tcg_debug_assert((opc & MO_BSWAP) == 0);

    switch (opc & (MO_SSIZE)) {
    case MO_UB:
        tcg_wasm_out_op_local_get(s, base);
        tcg_wasm_out_op_i32_wrap_i64(s);
        tcg_wasm_out_op_i64_load8_u(s, 0, 0);
        tcg_wasm_out_op_global_set_r(s, r);
        break;
    case MO_SB:
        tcg_wasm_out_op_local_get(s, base);
        tcg_wasm_out_op_i32_wrap_i64(s);
        tcg_wasm_out_op_i64_load8_s(s, 0, 0);
        tcg_wasm_out_op_global_set_r(s, r);
        break;
    case MO_UW:
        tcg_wasm_out_op_local_get(s, base);
        tcg_wasm_out_op_i32_wrap_i64(s);
        tcg_wasm_out_op_i64_load16_u(s, 0, 0);
        tcg_wasm_out_op_global_set_r(s, r);
        break;
    case MO_SW:
        tcg_wasm_out_op_local_get(s, base);
        tcg_wasm_out_op_i32_wrap_i64(s);
        tcg_wasm_out_op_i64_load16_s(s, 0, 0);
        tcg_wasm_out_op_global_set_r(s, r);
        break;
    case MO_UL:
        tcg_wasm_out_op_local_get(s, base);
        tcg_wasm_out_op_i32_wrap_i64(s);
        tcg_wasm_out_op_i64_load32_u(s, 0, 0);
        tcg_wasm_out_op_global_set_r(s, r);
        break;
    case MO_SL:
        tcg_wasm_out_op_local_get(s, base);
        tcg_wasm_out_op_i32_wrap_i64(s);
        tcg_wasm_out_op_i64_load32_s(s, 0, 0);
        tcg_wasm_out_op_global_set_r(s, r);
        break;
    case MO_UQ:
        tcg_wasm_out_op_local_get(s, base);
        tcg_wasm_out_op_i32_wrap_i64(s);
        tcg_wasm_out_op_i64_load(s, 0, 0);
        tcg_wasm_out_op_global_set_r(s, r);
        break;
    default:
        g_assert_not_reached();
    }
}

static void* qemu_ld_helper_ptr(uint32_t oi)
{
    MemOp mop = get_memop(oi);
    switch (mop & MO_SSIZE) {
    case MO_UB:
        return helper_ldub_mmu;
    case MO_SB:
        return helper_ldsb_mmu;
    case MO_UW:
        return helper_lduw_mmu;
    case MO_SW:
        return helper_ldsw_mmu;
    case MO_UL:
        return helper_ldul_mmu;
    case MO_SL:
        return helper_ldsl_mmu;
    case MO_UQ:
        return helper_ldq_mmu;
    default:
        g_assert_not_reached();
    }
}

static void tcg_wasm_out_qemu_ld(TCGContext *s, const TCGArg *args, bool is_64)
{
    TCGReg addr_reg;
    TCGReg data_reg;
    MemOpIdx oi;
    MemOp opc;

    data_reg = *args++;
    addr_reg = *args++;
    oi = *args++;
    opc = get_memop(oi);

    uint8_t base = tcg_wasm_out_tlb_load(s, addr_reg, oi, true);

    if (bb_ld_deopt && wasm_reg_locals) {
        tcg_wasm_out_qemu_ld_direct(s, data_reg, base, opc);
        return;
    }
    
    tcg_wasm_out_op_local_get(s, base);
    tcg_wasm_out_op_i64_eqz(s);
    tcg_wasm_out_op_if_noret(s);

    // path for miss case
    int helper_func_idx = (uint32_t)qemu_ld_helper_ptr(oi);
    int func_idx = get_wasm_helper_idx(s, helper_func_idx);
    if (func_idx < 0) {
        func_idx = wasm_register_helper_alloc_num(s);
        tcg_debug_assert(helper_func_idx >= 0);
        wasm_register_helper(s, func_idx, helper_func_idx);
        gen_func_type_qemu_ld(s, oi);
    }

    // save function pointer
    tcg_wasm_out_ctx_i32_store_const(s, DONE_FLAG_OFF, 0);

    tcg_wasm_out_op_else(s);

    // fast path
    tcg_wasm_out_qemu_ld_direct(s, data_reg, base, opc);

    tcg_wasm_out_op_end(s);

    int target_block_idx = wasm_block_current_idx(s) + 1;
    tb_resumes = true;
    te_reset();                     /* the locals are fresh when the code is resumed there */
    tcg_wasm_out_op_i64_const(s, target_block_idx);
    tcg_wasm_out_op_global_set(s, BLOCK_PTR_IDX);   /* resume point */

    tcg_wasm_out_op_end(s); // close if of this block (rewind skips this)
    env_cached = false;
    
    // block for calling helper (+1)
    int block_idx = wasm_alloc_block_idx(s);
    tcg_wasm_out_bp_get(s);
    tcg_wasm_out_op_i64_const(s, block_idx);
    tcg_wasm_out_op_i64_le_u(s);
    tcg_wasm_out_op_if_noret(s);
    wxc_reload_on_resume(s, block_idx);   /* xmmcache: entries survive a guest load/store */

    tcg_wasm_out_op_local_get(s, base);
    tcg_wasm_out_op_i64_eqz(s);
    tcg_wasm_out_op_if_noret(s);
    tcg_wasm_out_spill_regs(s);

    // call helper
    tcg_wasm_out_op_global_get_r(s, TCG_AREG0);
    tcg_wasm_out_op_i32_wrap_i64(s);
    tcg_wasm_out_op_global_get_r(s, addr_reg);
    tcg_wasm_out_op_i32_const(s, oi);
    tcg_wasm_out_op_i32_const(s, (int32_t)((intptr_t)s->code_ptr + bb_code_bias));

    tcg_wasm_out_op_call(s, func_idx);
    tcg_wasm_out_op_global_set_r(s, data_reg);
    tcg_wasm_out_ctx_i32_load(s, DONE_FLAG_OFF);
    tcg_wasm_out_op_i32_eqz(s);

    tcg_wasm_out_op_if_noret(s);
    tcg_wasm_out_op_i32_const(s, 0);
    tcg_wasm_out_op_return(s);
    tcg_wasm_out_op_end(s);
    tcg_wasm_out_op_end(s);
}

static void tcg_wasm_out_qemu_st_direct(TCGContext *s, TCGReg lo, uint8_t base, MemOp opc)
{
    /* Byte swapping is left to middle-end expansion. */
    tcg_debug_assert((opc & MO_BSWAP) == 0);

    switch (opc & (MO_SSIZE)) {
    case MO_8:
        tcg_wasm_out_op_local_get(s, base);
        tcg_wasm_out_op_i32_wrap_i64(s);
        tcg_wasm_out_op_global_get_r(s, lo);
        tcg_wasm_out_op_i64_store8(s, 0, 0);
        break;
    case MO_16:
        tcg_wasm_out_op_local_get(s, base);
        tcg_wasm_out_op_i32_wrap_i64(s);
        tcg_wasm_out_op_global_get_r(s, lo);
        tcg_wasm_out_op_i64_store16(s, 0, 0);
        break;
    case MO_32:
        tcg_wasm_out_op_local_get(s, base);
        tcg_wasm_out_op_i32_wrap_i64(s);
        tcg_wasm_out_op_global_get_r(s, lo);
        tcg_wasm_out_op_i64_store32(s, 0, 0);
        break;
    case MO_64:
        tcg_wasm_out_op_local_get(s, base);
        tcg_wasm_out_op_i32_wrap_i64(s);
        tcg_wasm_out_op_global_get_r(s, lo);
        tcg_wasm_out_op_i64_store(s, 0, 0);
        break;
    default:
        g_assert_not_reached();
    }
}

static void* qemu_st_helper_ptr(uint32_t oi)
{
    MemOp mop = get_memop(oi);
    switch (mop & MO_SIZE) {
    case MO_8:
        return helper_stb_mmu;
    case MO_16:
        return helper_stw_mmu;
    case MO_32:
        return helper_stl_mmu;
    case MO_64:
        return helper_stq_mmu;
    case MO_128:
        return helper_st16_mmu;
    default:
        g_assert_not_reached();
    }
}

static void tcg_wasm_out_qemu_st(TCGContext *s, const TCGArg *args, bool is_64)
{
    TCGReg addr_reg;
    TCGReg data_reg;
    MemOpIdx oi;
    MemOp opc;

    data_reg = *args++;
    addr_reg = *args++;
    oi = *args++;
    opc = get_memop(oi);

    uint8_t base = tcg_wasm_out_tlb_load(s, addr_reg, oi, false);

    if (bb_ld_deopt && wasm_reg_locals) {
        tcg_wasm_out_qemu_st_direct(s, data_reg, base, opc);
        return;
    }

    tcg_wasm_out_op_local_get(s, base);
    tcg_wasm_out_op_i64_eqz(s);
    tcg_wasm_out_op_if_noret(s);

    // path for miss case
    int helper_func_idx = (uint32_t)qemu_st_helper_ptr(oi);
    int func_idx = get_wasm_helper_idx(s, helper_func_idx);
    if (func_idx < 0) {
        func_idx = wasm_register_helper_alloc_num(s);
        tcg_debug_assert(helper_func_idx >= 0);
        wasm_register_helper(s, func_idx, helper_func_idx);
        gen_func_type_qemu_st(s, oi);
    }

    // save function pointer
    tcg_wasm_out_ctx_i32_store_const(s, DONE_FLAG_OFF, 0);

    tcg_wasm_out_op_else(s);

    // fast path
    tcg_wasm_out_qemu_st_direct(s, data_reg, base, opc);

    tcg_wasm_out_op_end(s);

    int target_block_idx = wasm_block_current_idx(s) + 1;
    tb_resumes = true;
    te_reset();                     /* the locals are fresh when the code is resumed there */
    tcg_wasm_out_op_i64_const(s, target_block_idx);
    tcg_wasm_out_op_global_set(s, BLOCK_PTR_IDX);   /* resume point */

    tcg_wasm_out_op_end(s); // close if of this block (rewind skips this)
    env_cached = false;

    // block for calling helper (+1)
    int block_idx = wasm_alloc_block_idx(s);
    tcg_wasm_out_bp_get(s);
    tcg_wasm_out_op_i64_const(s, block_idx);
    tcg_wasm_out_op_i64_le_u(s);
    tcg_wasm_out_op_if_noret(s);
    wxc_reload_on_resume(s, block_idx);   /* xmmcache: entries survive a guest load/store */

    tcg_wasm_out_op_local_get(s, base);
    tcg_wasm_out_op_i64_eqz(s);
    tcg_wasm_out_op_if_noret(s);
    tcg_wasm_out_spill_regs(s);

    // call helper
    tcg_wasm_out_op_global_get_r(s, TCG_AREG0);
    tcg_wasm_out_op_i32_wrap_i64(s);
    tcg_wasm_out_op_global_get_r(s, addr_reg);
    MemOp mop = get_memop(oi);
    switch (mop & MO_SSIZE) {
    case MO_UQ:
        tcg_wasm_out_op_global_get_r(s, data_reg);
        break;
    default:
        tcg_wasm_out_op_global_get_r(s, data_reg);
        tcg_wasm_out_op_i32_wrap_i64(s);
        break;
    }
    tcg_wasm_out_op_i32_const(s, oi);
    tcg_wasm_out_op_i32_const(s, (int32_t)((intptr_t)s->code_ptr + bb_code_bias));

    tcg_wasm_out_op_call(s, func_idx);

    tcg_wasm_out_ctx_i32_load(s, DONE_FLAG_OFF);
    tcg_wasm_out_op_i32_eqz(s);
    tcg_wasm_out_op_if_noret(s);
    tcg_wasm_out_op_i32_const(s, 0);
    tcg_wasm_out_op_return(s);
    tcg_wasm_out_op_end(s);
    tcg_wasm_out_op_end(s);
}

static bool patch_reloc(tcg_insn_unit *code_ptr_i, int type,
                        intptr_t value, intptr_t addend)
{
    int32_t *code_ptr = (int32_t*)code_ptr_i;
    intptr_t diff = value - (intptr_t)(code_ptr + 1);

    tcg_debug_assert(addend == 0);
    tcg_debug_assert(type == 20);

    if (diff == sextract32(diff, 0, type)) {
        tcg_patch32(code_ptr, deposit32(*code_ptr, 32 - type, type, diff));
        return true;
    }
    return false;
}

static void stack_bounds_check(TCGReg base, intptr_t offset)
{
    if (base == TCG_REG_CALL_STACK) {
        tcg_debug_assert(offset >= 0);
        tcg_debug_assert(offset < (TCG_STATIC_CALL_ARGS_SIZE +
                                   TCG_STATIC_FRAME_SIZE));
    }
}

static inline void tcg_tci_out32(TCGContext *s, uint32_t v)
{
    tcg_out32(s, v);
}

static uintptr_t cur_tci_ptr(TCGContext *s)
{
    return (uintptr_t)s->code_ptr;
}

static void tcg_tci_out_op_l(TCGContext *s, TCGOpcode op, TCGLabel *l0)
{
    uint32_t insn = 0;

    tcg_out_reloc(s, (void*)cur_tci_ptr(s), 20, l0, 0);
    insn = deposit32(insn, 0, 8, op);
    tcg_tci_out32(s, insn);
}

static void tcg_tci_out_op_p(TCGContext *s, TCGOpcode op, void *p0)
{
    uint32_t insn = 0;
    intptr_t diff;

    /* Special case for exit_tb: map null -> 0. */
    if (p0 == NULL) {
        diff = 0;
    } else {
        /* p0 is outside the code (the TB): relative to the live position when re-translating */
        diff = p0 - (void *)((uint8_t*)cur_tci_ptr(s) + bb_code_bias + 4);
        tcg_debug_assert(diff != 0);
        if (diff != sextract32(diff, 0, 20)) {
            tcg_raise_tb_overflow(s);
        }
    }
    insn = deposit32(insn, 0, 8, op);
    insn = deposit32(insn, 12, 20, diff);
    tcg_tci_out32(s, insn);
}

static void tcg_tci_out_op_r(TCGContext *s, TCGOpcode op, TCGReg r0)
{
    uint32_t insn = 0;

    insn = deposit32(insn, 0, 8, op);
    insn = deposit32(insn, 8, 4, r0);
    tcg_tci_out32(s, insn);
}

static void tcg_tci_out_op_v(TCGContext *s, TCGOpcode op)
{
    tcg_tci_out32(s, (uint8_t)op);
}

static void tcg_tci_out_op_ri(TCGContext *s, TCGOpcode op, TCGReg r0, int32_t i1)
{
    uint32_t insn = 0;

    tcg_debug_assert(i1 == sextract32(i1, 0, 20));
    insn = deposit32(insn, 0, 8, op);
    insn = deposit32(insn, 8, 4, r0);
    insn = deposit32(insn, 12, 20, i1);
    tcg_tci_out32(s, insn);
}

static void tcg_tci_out_op_rl(TCGContext *s, TCGOpcode op, TCGReg r0, TCGLabel *l1)
{
    uint32_t insn = 0;

    tcg_out_reloc(s, (void*)cur_tci_ptr(s), 20, l1, 0);
    insn = deposit32(insn, 0, 8, op);
    insn = deposit32(insn, 8, 4, r0);
    tcg_tci_out32(s, insn);
}

static void tcg_tci_out_op_rr(TCGContext *s, TCGOpcode op, TCGReg r0, TCGReg r1)
{
    uint32_t insn = 0;

    insn = deposit32(insn, 0, 8, op);
    insn = deposit32(insn, 8, 4, r0);
    insn = deposit32(insn, 12, 4, r1);
    tcg_tci_out32(s, insn);
}

static void tcg_tci_out_op_rrm(TCGContext *s, TCGOpcode op,
                           TCGReg r0, TCGReg r1, TCGArg m2)
{
    uint32_t insn = 0;

    tcg_debug_assert(m2 == extract32(m2, 0, 16));
    insn = deposit32(insn, 0, 8, op);
    insn = deposit32(insn, 8, 4, r0);
    insn = deposit32(insn, 12, 4, r1);
    insn = deposit32(insn, 16, 16, m2);
    tcg_tci_out32(s, insn);
}

static void tcg_tci_out_op_rrr(TCGContext *s, TCGOpcode op,
                           TCGReg r0, TCGReg r1, TCGReg r2)
{
    uint32_t insn = 0;

    insn = deposit32(insn, 0, 8, op);
    insn = deposit32(insn, 8, 4, r0);
    insn = deposit32(insn, 12, 4, r1);
    insn = deposit32(insn, 16, 4, r2);
    tcg_tci_out32(s, insn);
}

static void tcg_tci_out_op_rrs(TCGContext *s, TCGOpcode op,
                           TCGReg r0, TCGReg r1, intptr_t i2)
{
    uint32_t insn = 0;

    tcg_debug_assert(i2 == sextract32(i2, 0, 16));
    insn = deposit32(insn, 0, 8, op);
    insn = deposit32(insn, 8, 4, r0);
    insn = deposit32(insn, 12, 4, r1);
    insn = deposit32(insn, 16, 16, i2);
    tcg_tci_out32(s, insn);
}

static void tcg_tci_out_op_rrbb(TCGContext *s, TCGOpcode op, TCGReg r0,
                            TCGReg r1, uint8_t b2, uint8_t b3)
{
    uint32_t insn = 0;

    tcg_debug_assert(b2 == extract32(b2, 0, 6));
    tcg_debug_assert(b3 == extract32(b3, 0, 6));
    insn = deposit32(insn, 0, 8, op);
    insn = deposit32(insn, 8, 4, r0);
    insn = deposit32(insn, 12, 4, r1);
    insn = deposit32(insn, 16, 6, b2);
    insn = deposit32(insn, 22, 6, b3);
    tcg_tci_out32(s, insn);
}

static void tcg_tci_out_op_rrrc(TCGContext *s, TCGOpcode op,
                            TCGReg r0, TCGReg r1, TCGReg r2, TCGCond c3)
{
    uint32_t insn = 0;

    insn = deposit32(insn, 0, 8, op);
    insn = deposit32(insn, 8, 4, r0);
    insn = deposit32(insn, 12, 4, r1);
    insn = deposit32(insn, 16, 4, r2);
    insn = deposit32(insn, 20, 4, c3);
    tcg_tci_out32(s, insn);
}

static void tcg_tci_out_op_rrrbb(TCGContext *s, TCGOpcode op, TCGReg r0,
                             TCGReg r1, TCGReg r2, uint8_t b3, uint8_t b4)
{
    uint32_t insn = 0;

    tcg_debug_assert(b3 == extract32(b3, 0, 6));
    tcg_debug_assert(b4 == extract32(b4, 0, 6));
    insn = deposit32(insn, 0, 8, op);
    insn = deposit32(insn, 8, 4, r0);
    insn = deposit32(insn, 12, 4, r1);
    insn = deposit32(insn, 16, 4, r2);
    insn = deposit32(insn, 20, 6, b3);
    insn = deposit32(insn, 26, 6, b4);
    tcg_tci_out32(s, insn);
}

static void tcg_tci_out_op_rrrrr(TCGContext *s, TCGOpcode op, TCGReg r0,
                             TCGReg r1, TCGReg r2, TCGReg r3, TCGReg r4)
{
    uint32_t insn = 0;

    insn = deposit32(insn, 0, 8, op);
    insn = deposit32(insn, 8, 4, r0);
    insn = deposit32(insn, 12, 4, r1);
    insn = deposit32(insn, 16, 4, r2);
    insn = deposit32(insn, 20, 4, r3);
    insn = deposit32(insn, 24, 4, r4);
    tcg_tci_out32(s, insn);
}

static void tcg_tci_out_op_rrrr(TCGContext *s, TCGOpcode op,
                            TCGReg r0, TCGReg r1, TCGReg r2, TCGReg r3)
{
    uint32_t insn = 0;

    insn = deposit32(insn, 0, 8, op);
    insn = deposit32(insn, 8, 4, r0);
    insn = deposit32(insn, 12, 4, r1);
    insn = deposit32(insn, 16, 4, r2);
    insn = deposit32(insn, 20, 4, r3);
    tcg_tci_out32(s, insn);
}

static void tcg_tci_out_op_rrrrrc(TCGContext *s, TCGOpcode op,
                              TCGReg r0, TCGReg r1, TCGReg r2,
                              TCGReg r3, TCGReg r4, TCGCond c5)
{
    uint32_t insn = 0;

    insn = deposit32(insn, 0, 8, op);
    insn = deposit32(insn, 8, 4, r0);
    insn = deposit32(insn, 12, 4, r1);
    insn = deposit32(insn, 16, 4, r2);
    insn = deposit32(insn, 20, 4, r3);
    insn = deposit32(insn, 24, 4, r4);
    insn = deposit32(insn, 28, 4, c5);
    tcg_tci_out32(s, insn);
}

static void tcg_tci_out_op_rrrrrr(TCGContext *s, TCGOpcode op,
                              TCGReg r0, TCGReg r1, TCGReg r2,
                              TCGReg r3, TCGReg r4, TCGReg r5)
{
    uint32_t insn = 0;

    insn = deposit32(insn, 0, 8, op);
    insn = deposit32(insn, 8, 4, r0);
    insn = deposit32(insn, 12, 4, r1);
    insn = deposit32(insn, 16, 4, r2);
    insn = deposit32(insn, 20, 4, r3);
    insn = deposit32(insn, 24, 4, r4);
    insn = deposit32(insn, 28, 4, r5);
    tcg_tci_out32(s, insn);
}

/*
 * Bootbox: fused interpreter forms (/bootbox-tune tcifuse, tcg/wasm32.c). The fast interpreter spends most
 * of its time in the dispatch branch, so the commonest sequences get an opcode of their own on their
 * first word: movi+add, movi+store, load+movi+add, compare+branch. Later words are unchanged.
 */
extern int bb_tci_fuse;
QEMU_BUILD_BUG_ON(INDEX_op_tci_ld64_add_st64 > 255);
static __thread uint32_t *bb_tci_last_movi, *bb_tci_last_ld64;
static __thread uint32_t *bb_tci_last_ld32, *bb_tci_last_st64, *bb_tci_last_add, *bb_tci_last_head;
static inline void bb_tci_refuse(uint32_t *p, TCGOpcode op)
{
    *p = deposit32(*p, 0, 8, op);
}
static inline bool bb_tci_prev_is(uint32_t *p, uint32_t *last, TCGOpcode op)
{
    return p == last && extract32(*p, 0, 8) == op;
}
static inline int bb_tci_cond_idx(TCGCond c)
{
    switch (c) {
    case TCG_COND_EQ: return 0;
    case TCG_COND_NE: return 1;
    case TCG_COND_LT: return 2;
    case TCG_COND_GE: return 3;
    case TCG_COND_LE: return 4;
    case TCG_COND_GT: return 5;
    case TCG_COND_LTU: return 6;
    case TCG_COND_GEU: return 7;
    case TCG_COND_LEU: return 8;
    case TCG_COND_GTU: return 9;
    default: return -1;
    }
}

static void tcg_tci_out_movi(TCGContext *s, TCGType type,
                         TCGReg ret, tcg_target_long arg)
{
    switch (type) {
    case TCG_TYPE_I32:
#if TCG_TARGET_REG_BITS == 64
        arg = (int32_t)arg;
        /* fall through */
    case TCG_TYPE_I64:
#endif
        break;
    default:
        g_assert_not_reached();
    }

    if (arg == sextract32(arg, 0, 20)) {
        bb_tci_last_movi = (uint32_t *)cur_tci_ptr(s);
        tcg_tci_out_op_ri(s, INDEX_op_tci_movi, ret, arg);
    } else {
        uint32_t insn = 0;

        new_pool_label(s, arg, 20, (void*)cur_tci_ptr(s), 0);
        insn = deposit32(insn, 0, 8, INDEX_op_tci_movl);
        insn = deposit32(insn, 8, 4, ret);
        tcg_tci_out32(s, insn);
    }
}

static void tcg_tci_out_ldst(TCGContext *s, TCGOpcode op, TCGReg val,
                         TCGReg base, intptr_t offset)
{
    stack_bounds_check(base, offset);
    if (offset != sextract32(offset, 0, 16)) {
        tcg_tci_out_movi(s, TCG_TYPE_PTR, TCG_REG_TMP, offset);
        tcg_tci_out_op_rrr(s, (TCG_TARGET_REG_BITS == 32
                           ? INDEX_op_add_i32 : INDEX_op_add_i64),
                       TCG_REG_TMP, TCG_REG_TMP, base);
        base = TCG_REG_TMP;
        offset = 0;
    }
    if (bb_tci_fuse & 12) {
        uint32_t *p = (uint32_t *)cur_tci_ptr(s);
        if (op == INDEX_op_ld_i64) {
            bb_tci_last_ld64 = p;
        } else if (op == INDEX_op_ld_i32) {
            bb_tci_last_ld32 = p;
        } else if ((bb_tci_fuse & 16) && op == INDEX_op_st8_i32 && p - 4 == bb_tci_last_head
                   && extract32(p[-4], 0, 8) == INDEX_op_tci_head2) {
            bb_tci_refuse(p - 4, INDEX_op_tci_head3);       /* TB head: load, compare with 0, branch, store */
        } else if ((bb_tci_fuse & 16) && op == INDEX_op_st_i64 && offset == sextract32(offset, 0, 16)
                   && !bb_tci_prev_is(p - 1, bb_tci_last_movi, INDEX_op_tci_movi)) {
            if (bb_tci_prev_is(p - 3, bb_tci_last_ld64, INDEX_op_tci_ld64_movi_add)) {
                bb_tci_refuse(p - 3, INDEX_op_tci_ld64_movi_add_st64);
            } else if (bb_tci_prev_is(p - 1, bb_tci_last_add, INDEX_op_add_i64)) {
                if (bb_tci_prev_is(p - 2, bb_tci_last_ld64, INDEX_op_tci_ld64_add)) {
                    bb_tci_refuse(p - 2, INDEX_op_tci_ld64_add_st64);
                } else {
                    bb_tci_refuse(p - 1, INDEX_op_tci_add_st64);
                }
            } else if (bb_tci_prev_is(p - 1, bb_tci_last_ld64, INDEX_op_ld_i64)) {
                bb_tci_refuse(p - 1, INDEX_op_tci_ld64_st64);
            } else if (bb_tci_prev_is(p - 1, bb_tci_last_st64, INDEX_op_st_i64)) {
                bb_tci_refuse(p - 1, INDEX_op_tci_st64_st64);   /* this word is its second half: not a first */
            } else {
                bb_tci_last_st64 = p;
            }
        } else if ((bb_tci_fuse & 8) && bb_tci_prev_is(p - 1, bb_tci_last_movi, INDEX_op_tci_movi)) {
            if (op == INDEX_op_st_i64) {
                bb_tci_refuse(p - 1, INDEX_op_tci_movi_st64);
            } else if (op == INDEX_op_st_i32 || op == INDEX_op_st32_i64) {
                bb_tci_refuse(p - 1, INDEX_op_tci_movi_st32);
            }
        }
    }
    tcg_tci_out_op_rrs(s, op, val, base, offset);
}

static bool tcg_tci_out_mov(TCGContext *s, TCGType type, TCGReg ret, TCGReg arg)
{
    switch (type) {
    case TCG_TYPE_I32:
        tcg_tci_out_op_rr(s, INDEX_op_mov_i32, ret, arg);
        break;
#if TCG_TARGET_REG_BITS == 64
    case TCG_TYPE_I64:
        tcg_tci_out_op_rr(s, INDEX_op_mov_i64, ret, arg);
        break;
#endif
    default:
        g_assert_not_reached();
    }
    return true;
}

static void tcg_tci_out_ext8s(TCGContext *s, TCGType type, TCGReg rd, TCGReg rs)
{
    switch (type) {
    case TCG_TYPE_I32:
        tcg_debug_assert(TCG_TARGET_HAS_ext8s_i32);
        tcg_tci_out_op_rr(s, INDEX_op_ext8s_i32, rd, rs);
        break;
#if TCG_TARGET_REG_BITS == 64
    case TCG_TYPE_I64:
        tcg_debug_assert(TCG_TARGET_HAS_ext8s_i64);
        tcg_tci_out_op_rr(s, INDEX_op_ext8s_i64, rd, rs);
        break;
#endif
    default:
        g_assert_not_reached();
    }
}

static void tcg_tci_out_ext8u(TCGContext *s, TCGReg rd, TCGReg rs)
{
    if (TCG_TARGET_REG_BITS == 64) {
        tcg_debug_assert(TCG_TARGET_HAS_ext8u_i64);
        tcg_tci_out_op_rr(s, INDEX_op_ext8u_i64, rd, rs);
    } else {
        tcg_debug_assert(TCG_TARGET_HAS_ext8u_i32);
        tcg_tci_out_op_rr(s, INDEX_op_ext8u_i32, rd, rs);
    }
}

static void tcg_tci_out_ext16s(TCGContext *s, TCGType type, TCGReg rd, TCGReg rs)
{
    switch (type) {
    case TCG_TYPE_I32:
        tcg_debug_assert(TCG_TARGET_HAS_ext16s_i32);
        tcg_tci_out_op_rr(s, INDEX_op_ext16s_i32, rd, rs);
        break;
#if TCG_TARGET_REG_BITS == 64
    case TCG_TYPE_I64:
        tcg_debug_assert(TCG_TARGET_HAS_ext16s_i64);
        tcg_tci_out_op_rr(s, INDEX_op_ext16s_i64, rd, rs);
        break;
#endif
    default:
        g_assert_not_reached();
    }
}

static void tcg_tci_out_ext16u(TCGContext *s, TCGReg rd, TCGReg rs)
{
    if (TCG_TARGET_REG_BITS == 64) {
        tcg_debug_assert(TCG_TARGET_HAS_ext16u_i64);
        tcg_tci_out_op_rr(s, INDEX_op_ext16u_i64, rd, rs);
    } else {
        tcg_debug_assert(TCG_TARGET_HAS_ext16u_i32);
        tcg_tci_out_op_rr(s, INDEX_op_ext16u_i32, rd, rs);
    }
}

static void tcg_tci_out_ext32s(TCGContext *s, TCGReg rd, TCGReg rs)
{
    tcg_debug_assert(TCG_TARGET_REG_BITS == 64);
    tcg_debug_assert(TCG_TARGET_HAS_ext32s_i64);
    tcg_tci_out_op_rr(s, INDEX_op_ext32s_i64, rd, rs);
}

static void tcg_tci_out_ext32u(TCGContext *s, TCGReg rd, TCGReg rs)
{
    tcg_debug_assert(TCG_TARGET_REG_BITS == 64);
    tcg_debug_assert(TCG_TARGET_HAS_ext32u_i64);
    tcg_tci_out_op_rr(s, INDEX_op_ext32u_i64, rd, rs);
}

static void tcg_tci_out_exts_i32_i64(TCGContext *s, TCGReg rd, TCGReg rs)
{
    tcg_tci_out_ext32s(s, rd, rs);
}

static void tcg_tci_out_extu_i32_i64(TCGContext *s, TCGReg rd, TCGReg rs)
{
    tcg_tci_out_ext32u(s, rd, rs);
}

static void tcg_tci_out_extrl_i64_i32(TCGContext *s, TCGReg rd, TCGReg rs)
{
    tcg_debug_assert(TCG_TARGET_REG_BITS == 64);
    tcg_tci_out_mov(s, TCG_TYPE_I32, rd, rs);
}

static void tcg_tci_out_call(TCGContext *s, const tcg_insn_unit *func,
                         const TCGHelperInfo *info)
{
    ffi_cif *cif = info->cif;
    uint32_t insn = 0;
    uint8_t which;

    if (cif->rtype == &ffi_type_void) {
        which = 0;
    } else {
        tcg_debug_assert(cif->rtype->size == 4 ||
                         cif->rtype->size == 8 ||
                         cif->rtype->size == 16);
        which = ctz32(cif->rtype->size) - 1;
    }
    bb_cold_name((void *)func, info->name);   /* stats=2: names for the cold-op histogram */
    new_pool_l2(s, 20, (void*)cur_tci_ptr(s), 0, (uintptr_t)func, (uintptr_t)cif);
    insn = deposit32(insn, 0, 8, INDEX_op_call);
    insn = deposit32(insn, 8, 4, which);
    tcg_tci_out32(s, insn);
}

#if TCG_TARGET_REG_BITS == 64
# define CASE_32_64(x) \
        case glue(glue(INDEX_op_, x), _i64): \
        case glue(glue(INDEX_op_, x), _i32):
# define CASE_64(x) \
        case glue(glue(INDEX_op_, x), _i64):
#else
# define CASE_32_64(x) \
        case glue(glue(INDEX_op_, x), _i32):
# define CASE_64(x)
#endif

static void tcg_tci_out_exit_tb(TCGContext *s, uintptr_t arg)
{
    tcg_tci_out_op_p(s, INDEX_op_exit_tb, (void *)arg);
}

static void tcg_tci_out_goto_tb(TCGContext *s, int which)
{
    /* indirect jump method. */
    tcg_tci_out_op_p(s, INDEX_op_goto_tb, (void *)get_jmp_target_addr(s, which));
    set_jmp_reset_offset(s, which);
}

static void tcg_out_nop_fill(tcg_insn_unit *p, int count)
{
    int32_t *p2 = (int32_t*)p;
    memset(p2, 0, sizeof(*p2) * count);
}

static void tcg_out_goto_ptr(TCGContext *s, TCGOpcode opc, TCGReg arg)
{
    tcg_tci_out_op_r(s, opc, arg);
    tcg_wasm_out_goto_ptr(s, arg);
}
static void tcg_out_br(TCGContext *s, TCGOpcode opc, TCGLabel *l)
{
    tcg_tci_out_op_l(s, opc, l);
    tcg_wasm_out_br(s, l);
}
static void tcg_out_setcond_i32(TCGContext *s, TCGOpcode opc, TCGCond cond, TCGReg ret,
                            TCGReg arg1, TCGReg arg2)
{
    tcg_tci_out_op_rrrc(s, opc, ret, arg1, arg2, cond);
    tcg_wasm_out_setcond_i32(s, cond, ret, arg1, arg2);
}
static void tcg_out_setcond_i64(TCGContext *s, TCGOpcode opc, TCGCond cond, TCGReg ret,
                            TCGReg arg1, TCGReg arg2)
{
    tcg_tci_out_op_rrrc(s, opc, ret, arg1, arg2, cond);
    tcg_wasm_out_setcond_i64(s, cond, ret, arg1, arg2);
}
static void tcg_out_movcond_i32(TCGContext *s, TCGOpcode opc, TCGCond cond, TCGReg ret,
                            TCGReg c1, TCGReg c2, TCGReg v1, TCGReg v2)
{
    tcg_tci_out_op_rrrrrc(s, opc, ret, c1, c2, v1, v2, cond);
    tcg_wasm_out_movcond_i32(s, cond, ret, c1, c2, v1, v2);
}
static void tcg_out_movcond_i64(TCGContext *s, TCGOpcode opc, TCGCond cond, TCGReg ret,
                            TCGReg c1, TCGReg c2, TCGReg v1, TCGReg v2)
{
    tcg_tci_out_op_rrrrrc(s, opc, ret, c1, c2, v1, v2, cond);
    tcg_wasm_out_movcond_i64(s, cond, ret, c1, c2, v1, v2);
}
static void tcg_out_ld(TCGContext *s, TCGType type, TCGReg val, TCGReg base,
                       intptr_t offset)
{
    switch (type) {
    case TCG_TYPE_I32:
        tcg_tci_out_ldst(s, INDEX_op_ld_i32, val, base, offset);
        break;
    case TCG_TYPE_I64:
        tcg_tci_out_ldst(s, INDEX_op_ld_i64, val, base, offset);
        break;
    default:
        g_assert_not_reached();
    }
    tcg_wasm_out_ld(s, type, val, base, offset);
}
static void tcg_out_ld8s(TCGContext *s, TCGOpcode opc, TCGType type, TCGReg val, TCGReg base,
                       intptr_t offset)
{
    tcg_tci_out_ldst(s, opc, val, base, offset);
    gc_read(base, offset, 1);
    tcg_wasm_out_ld8s(s, type, val, base, offset);
}
static void tcg_out_ld8u(TCGContext *s, TCGOpcode opc, TCGType type, TCGReg val, TCGReg base,
                       intptr_t offset)
{
    tcg_tci_out_ldst(s, opc, val, base, offset);
    gc_read(base, offset, 1);
    tcg_wasm_out_ld8u(s, type, val, base, offset);
}
static void tcg_out_ld16s(TCGContext *s, TCGOpcode opc, TCGType type, TCGReg val, TCGReg base,
                       intptr_t offset)
{
    tcg_tci_out_ldst(s, opc, val, base, offset);
    gc_read(base, offset, 2);
    tcg_wasm_out_ld16s(s, type, val, base, offset);
}
static void tcg_out_ld16u(TCGContext *s, TCGOpcode opc, TCGType type, TCGReg val, TCGReg base,
                       intptr_t offset)
{
    tcg_tci_out_ldst(s, opc, val, base, offset);
    gc_read(base, offset, 2);
    tcg_wasm_out_ld16u(s, type, val, base, offset);
}
static void tcg_out_ld32s(TCGContext *s, TCGOpcode opc, TCGType type, TCGReg val, TCGReg base,
                       intptr_t offset)
{
    tcg_tci_out_ldst(s, opc, val, base, offset);
    if (gc_on && !gc_chk_at && base == TCG_AREG0 && offset == BB_ICOUNT_OFF) {
        struct bb_gcent *e = gc_new(gc_chk, 7);
        env_cached = false;
        tcg_wasm_out_ld32s(s, type, val, base, offset);
        env_cached = false;
        e->len = cur_sub_buf_off_rel() - e->off;
        gc_chk_at = 1;
        return;
    }
    gc_read(base, offset, 4);
    tcg_wasm_out_ld32s(s, type, val, base, offset);
}
static void tcg_out_ld32u(TCGContext *s, TCGOpcode opc, TCGType type, TCGReg val, TCGReg base,
                       intptr_t offset)
{
    tcg_tci_out_ldst(s, opc, val, base, offset);
    gc_read(base, offset, 4);
    tcg_wasm_out_ld32u(s, type, val, base, offset);
}
static void tcg_out_st(TCGContext *s, TCGType type, TCGReg val, TCGReg base,
                       intptr_t offset)
{
    switch (type) {
    case TCG_TYPE_I32:
        tcg_tci_out_ldst(s, INDEX_op_st_i32, val, base, offset);
        break;
    case TCG_TYPE_I64:
        tcg_tci_out_ldst(s, INDEX_op_st_i64, val, base, offset);
        break;
    default:
        g_assert_not_reached();
    }
    tcg_wasm_out_st(s, type, val, base, offset);
    if (base == TCG_AREG0) {
        gc_stored(s, offset, type == TCG_TYPE_I32 ? 4 : 8, val);
    }
}
static void tcg_out_st8(TCGContext *s, TCGOpcode opc, TCGType type, TCGReg val, TCGReg base,
                       intptr_t offset)
{
    tcg_tci_out_ldst(s, opc, val, base, offset);
    if (base == TCG_AREG0 && bb_gc_region && gc_on &&
        offset == (intptr_t)offsetof(CPUNegativeOffsetState, can_do_io) - (intptr_t)sizeof(CPUNegativeOffsetState)) {
        /* every TB clears it at its start (true only from the last instruction a TB may have: the
         * second store of a longer TB, the only one of a TB limited to one instruction) */
        struct bb_gcent *e = gc_new(bb_regen_max == 1, 4);
        env_cached = false;
        tcg_wasm_out_st8(s, type, val, base, offset);
        env_cached = false;
        e->len = cur_sub_buf_off_rel() - e->off;
        return;
    }
    tcg_wasm_out_st8(s, type, val, base, offset);
    if (base == TCG_AREG0) {
        gc_stored(s, offset, 1, val);
    }
}
static void tcg_out_st16(TCGContext *s, TCGOpcode opc, TCGType type, TCGReg val, TCGReg base,
                       intptr_t offset)
{
    tcg_tci_out_ldst(s, opc, val, base, offset);
    tcg_wasm_out_st16(s, type, val, base, offset);
    if (base == TCG_AREG0) {
        gc_stored(s, offset, 2, val);
    }
}
static void tcg_out_st32(TCGContext *s, TCGOpcode opc, TCGType type, TCGReg val, TCGReg base,
                       intptr_t offset)
{
    tcg_tci_out_ldst(s, opc, val, base, offset);
    tcg_wasm_out_st32(s, type, val, base, offset);
    if (base == TCG_AREG0) {
        gc_stored(s, offset, 4, val);
    }
}
static void tcg_out_i64_calc_add(TCGContext *s, TCGOpcode opc, TCGReg ret, TCGReg arg1, TCGReg arg2)
{
    if (bb_tci_fuse & 4) {
        uint32_t *p = (uint32_t *)cur_tci_ptr(s);
        if (bb_tci_prev_is(p - 1, bb_tci_last_movi, INDEX_op_tci_movi)) {
            bb_tci_refuse(p - 1, INDEX_op_tci_movi_add);
            if (bb_tci_prev_is(p - 2, bb_tci_last_ld64, INDEX_op_ld_i64)) {
                bb_tci_refuse(p - 2, INDEX_op_tci_ld64_movi_add);
            }
        } else if ((bb_tci_fuse & 16) && opc == INDEX_op_add_i64) {
            if (bb_tci_prev_is(p - 1, bb_tci_last_ld64, INDEX_op_ld_i64)) {
                bb_tci_refuse(p - 1, INDEX_op_tci_ld64_add);
            }
            bb_tci_last_add = p;
        }
    }
    tcg_tci_out_op_rrr(s, opc, ret, arg1, arg2);
    tcg_wasm_out_i64_calc_add(s, ret, arg1, arg2);
}
static void tcg_out_i64_calc_sub(TCGContext *s, TCGOpcode opc, TCGReg ret, TCGReg arg1, TCGReg arg2)
{
    tcg_tci_out_op_rrr(s, opc, ret, arg1, arg2);
    tcg_wasm_out_i64_calc_sub(s, ret, arg1, arg2);
}
static void tcg_out_i64_calc_mul(TCGContext *s, TCGOpcode opc, TCGReg ret, TCGReg arg1, TCGReg arg2)
{
    tcg_tci_out_op_rrr(s, opc, ret, arg1, arg2);
    tcg_wasm_out_i64_calc_mul(s, ret, arg1, arg2);
}
static void tcg_out_i64_calc_and(TCGContext *s, TCGOpcode opc, TCGReg ret, TCGReg arg1, TCGReg arg2)
{
    tcg_tci_out_op_rrr(s, opc, ret, arg1, arg2);
    tcg_wasm_out_i64_calc_and(s, ret, arg1, arg2);
}
static void tcg_out_i64_calc_or(TCGContext *s, TCGOpcode opc, TCGReg ret, TCGReg arg1, TCGReg arg2)
{
    tcg_tci_out_op_rrr(s, opc, ret, arg1, arg2);
    tcg_wasm_out_i64_calc_or(s, ret, arg1, arg2);
}
static void tcg_out_i64_calc_xor(TCGContext *s, TCGOpcode opc, TCGReg ret, TCGReg arg1, TCGReg arg2)
{
    tcg_tci_out_op_rrr(s, opc, ret, arg1, arg2);
    tcg_wasm_out_i64_calc_xor(s, ret, arg1, arg2);
}
static void tcg_out_shl(TCGContext *s, TCGOpcode opc, TCGType type, TCGReg ret, TCGReg arg1, TCGReg arg2)
{
    tcg_tci_out_op_rrr(s, opc, ret, arg1, arg2);
    tcg_wasm_out_shl(s, type, ret, arg1, arg2);
}
static void tcg_out_i64_calc_shl(TCGContext *s, TCGOpcode opc, TCGReg ret, TCGReg arg1, TCGReg arg2)
{
    tcg_tci_out_op_rrr(s, opc, ret, arg1, arg2);
    tcg_wasm_out_i64_calc_shl(s, ret, arg1, arg2);
}
static void tcg_out_shr_u(TCGContext *s, TCGOpcode opc, TCGType type, TCGReg ret, TCGReg arg1, TCGReg arg2)
{
    tcg_tci_out_op_rrr(s, opc, ret, arg1, arg2);
    tcg_wasm_out_shr_u(s, type, ret, arg1, arg2);
}
static void tcg_out_i64_calc_shr_u(TCGContext *s, TCGOpcode opc, TCGReg ret, TCGReg arg1, TCGReg arg2)
{
    tcg_tci_out_op_rrr(s, opc, ret, arg1, arg2);
    tcg_wasm_out_i64_calc_shr_u(s, ret, arg1, arg2);
}
static void tcg_out_shr_s(TCGContext *s, TCGOpcode opc, TCGType type, TCGReg ret, TCGReg arg1, TCGReg arg2)
{
    tcg_tci_out_op_rrr(s, opc, ret, arg1, arg2);
    tcg_wasm_out_shr_s(s, type, ret, arg1, arg2);
}
static void tcg_out_i64_calc_shr_s(TCGContext *s, TCGOpcode opc, TCGReg ret, TCGReg arg1, TCGReg arg2)
{
    tcg_tci_out_op_rrr(s, opc, ret, arg1, arg2);
    tcg_wasm_out_i64_calc_shr_s(s, ret, arg1, arg2);
}
static void tcg_out_i64_calc_rotl(TCGContext *s, TCGOpcode opc, TCGReg ret, TCGReg arg1, TCGReg arg2)
{
    tcg_tci_out_op_rrr(s, opc, ret, arg1, arg2);
    tcg_wasm_out_i64_calc_rotl(s, ret, arg1, arg2);
}
static void tcg_out_i32_rotl(TCGContext *s, TCGOpcode opc, TCGReg ret, TCGReg arg1, TCGReg arg2)
{
    tcg_tci_out_op_rrr(s, opc, ret, arg1, arg2);
    tcg_wasm_out_i32_rotl(s, ret, arg1, arg2);
}
static void tcg_out_i32_rotr(TCGContext *s, TCGOpcode opc, TCGReg ret, TCGReg arg1, TCGReg arg2)
{
    tcg_tci_out_op_rrr(s, opc, ret, arg1, arg2);
    tcg_wasm_out_i32_rotr(s, ret, arg1, arg2);
}
static void tcg_out_i64_calc_rotr(TCGContext *s, TCGOpcode opc, TCGReg ret, TCGReg arg1, TCGReg arg2)
{
    tcg_tci_out_op_rrr(s, opc, ret, arg1, arg2);
    tcg_wasm_out_i64_calc_rotr(s, ret, arg1, arg2);
}
static void tcg_out_i64_calc_div_s(TCGContext *s, TCGOpcode opc, TCGType type, TCGReg ret, TCGReg arg1, TCGReg arg2)
{
    tcg_tci_out_op_rrr(s, opc, ret, arg1, arg2);
    tcg_wasm_out_div_s(s, type, ret, arg1, arg2);
}
static void tcg_out_i64_calc_div_u(TCGContext *s, TCGOpcode opc, TCGType type, TCGReg ret, TCGReg arg1, TCGReg arg2)
{
    tcg_tci_out_op_rrr(s, opc, ret, arg1, arg2);
    tcg_wasm_out_div_u(s, type, ret, arg1, arg2);
}
static void tcg_out_i64_calc_rem_s(TCGContext *s, TCGOpcode opc, TCGType type, TCGReg ret, TCGReg arg1, TCGReg arg2)
{
    tcg_tci_out_op_rrr(s, opc, ret, arg1, arg2);
    tcg_wasm_out_rem_s(s, type, ret, arg1, arg2);
}
static void tcg_out_i64_calc_rem_u(TCGContext *s, TCGOpcode opc, TCGType type, TCGReg ret, TCGReg arg1, TCGReg arg2)
{
    tcg_tci_out_op_rrr(s, opc, ret, arg1, arg2);
    tcg_wasm_out_rem_u(s, type, ret, arg1, arg2);
}
static void tcg_out_andc(TCGContext *s, TCGOpcode opc, TCGReg ret, TCGReg arg1, TCGReg arg2)
{
    tcg_tci_out_op_rrr(s, opc, ret, arg1, arg2);
    tcg_wasm_out_andc(s, ret, arg1, arg2);
}
static void tcg_out_orc(TCGContext *s, TCGOpcode opc, TCGReg ret, TCGReg arg1, TCGReg arg2)
{
    tcg_tci_out_op_rrr(s, opc, ret, arg1, arg2);
    tcg_wasm_out_orc(s, ret, arg1, arg2);
}
static void tcg_out_eqv(TCGContext *s, TCGOpcode opc, TCGReg ret, TCGReg arg1, TCGReg arg2)
{
    tcg_tci_out_op_rrr(s, opc, ret, arg1, arg2);
    tcg_wasm_out_eqv(s, ret, arg1, arg2);
}
static void tcg_out_nand(TCGContext *s, TCGOpcode opc, TCGReg ret, TCGReg arg1, TCGReg arg2)
{
    tcg_tci_out_op_rrr(s, opc, ret, arg1, arg2);
    tcg_wasm_out_nand(s, ret, arg1, arg2);
}
static void tcg_out_nor(TCGContext *s, TCGOpcode opc, TCGReg ret, TCGReg arg1, TCGReg arg2)
{
    tcg_tci_out_op_rrr(s, opc, ret, arg1, arg2);
    tcg_wasm_out_nor(s, ret, arg1, arg2);
}
static void tcg_out_clz32(TCGContext *s, TCGOpcode opc, TCGReg ret, TCGReg arg1, TCGReg arg2)
{
    tcg_tci_out_op_rrr(s, opc, ret, arg1, arg2);
    tcg_wasm_out_clz32(s, ret, arg1, arg2);
}
static void tcg_out_clz64(TCGContext *s, TCGOpcode opc, TCGReg ret, TCGReg arg1, TCGReg arg2)
{
    tcg_tci_out_op_rrr(s, opc, ret, arg1, arg2);
    tcg_wasm_out_clz64(s, ret, arg1, arg2);
}
static void tcg_out_ctz32(TCGContext *s, TCGOpcode opc, TCGReg ret, TCGReg arg1, TCGReg arg2)
{
    tcg_tci_out_op_rrr(s, opc, ret, arg1, arg2);
    tcg_wasm_out_ctz32(s, ret, arg1, arg2);
}
static void tcg_out_ctz64(TCGContext *s, TCGOpcode opc, TCGReg ret, TCGReg arg1, TCGReg arg2)
{
    tcg_tci_out_op_rrr(s, opc, ret, arg1, arg2);
    tcg_wasm_out_ctz64(s, ret, arg1, arg2);
}
static void tcg_out_brcond_i32(TCGContext *s, TCGOpcode opc, TCGCond cond, TCGReg arg1,
                           TCGReg arg2, TCGLabel *l)
{
    TCGOpcode sop = (opc == INDEX_op_brcond_i32 ? INDEX_op_setcond_i32 : INDEX_op_setcond_i64);
    int ci = (bb_tci_fuse & 2) ? bb_tci_cond_idx(cond) : -1;
    uint32_t *p = (uint32_t *)cur_tci_ptr(s);
    if (ci >= 0) {
        sop = (opc == INDEX_op_brcond_i32 ? INDEX_op_tci_brc32_0 : INDEX_op_tci_brc64_0) + ci;
        if (bb_tci_prev_is(p - 1, bb_tci_last_movi, INDEX_op_tci_movi)) {
            bb_tci_refuse(p - 1, (opc == INDEX_op_brcond_i32 ? INDEX_op_tci_ibrc32_0 : INDEX_op_tci_ibrc64_0) + ci);
            if ((bb_tci_fuse & 16) && opc == INDEX_op_brcond_i32 && ci == 2
                && bb_tci_prev_is(p - 2, bb_tci_last_ld32, INDEX_op_ld_i32)) {
                bb_tci_refuse(p - 2, INDEX_op_tci_head2);
                bb_tci_last_head = p - 2;
            }
        }
    }
    tcg_tci_out_op_rrrc(s, sop, TCG_REG_TMP, arg1, arg2, cond);
    tcg_tci_out_op_rl(s, opc, TCG_REG_TMP, l);
    if (gc_on && gc_chk_at == 1) {
        struct bb_gcent *e = gc_new(gc_chk, 7);
        tcg_wasm_out_brcond_i32(s, cond, arg1, arg2, l);
        e->len = cur_sub_buf_off_rel() - e->off;
        gc_chk_at = 2;
        return;
    }
    tcg_wasm_out_brcond_i32(s, cond, arg1, arg2, l);

}
static void tcg_out_brcond_i64(TCGContext *s, TCGOpcode opc, TCGCond cond, TCGReg arg1,
                           TCGReg arg2, TCGLabel *l)
{
    TCGOpcode sop = (opc == INDEX_op_brcond_i32 ? INDEX_op_setcond_i32 : INDEX_op_setcond_i64);
    int ci = (bb_tci_fuse & 2) ? bb_tci_cond_idx(cond) : -1;
    uint32_t *p = (uint32_t *)cur_tci_ptr(s);
    if (ci >= 0) {
        sop = (opc == INDEX_op_brcond_i32 ? INDEX_op_tci_brc32_0 : INDEX_op_tci_brc64_0) + ci;
        if (bb_tci_prev_is(p - 1, bb_tci_last_movi, INDEX_op_tci_movi)) {
            bb_tci_refuse(p - 1, (opc == INDEX_op_brcond_i32 ? INDEX_op_tci_ibrc32_0 : INDEX_op_tci_ibrc64_0) + ci);
        }
    }
    tcg_tci_out_op_rrrc(s, sop, TCG_REG_TMP, arg1, arg2, cond);
    tcg_tci_out_op_rl(s, opc, TCG_REG_TMP, l);
    tcg_wasm_out_brcond_i64(s, cond, arg1, arg2, l);

}
static void tcg_out_neg(TCGContext *s, TCGOpcode opc, TCGReg ret, TCGReg arg)
{
    tcg_tci_out_op_rr(s, opc, ret, arg);
    tcg_wasm_out_neg(s, ret, arg);
}
static void tcg_out_not(TCGContext *s, TCGOpcode opc, TCGReg ret, TCGReg arg)
{
    tcg_tci_out_op_rr(s, opc, ret, arg);
    tcg_wasm_out_not(s, ret, arg);
}
static void tcg_out_ctpop_i32(TCGContext *s, TCGOpcode opc, TCGReg dest, TCGReg src)
{
    tcg_tci_out_op_rr(s, opc, dest, src);
    tcg_wasm_out_ctpop_i32(s, dest, src);
}
static void tcg_out_ctpop_i64(TCGContext *s, TCGOpcode opc, TCGReg dest, TCGReg src)
{
    tcg_tci_out_op_rr(s, opc, dest, src);
    tcg_wasm_out_ctpop_i64(s, dest, src);
}
/*
 * add2_i32/sub2_i32: the low words are 32-bit values, so the carry/borrow
 * comes out of bit 32 of a zero-extended 64-bit add/sub. (The generic i64
 * sequence compares the 64-bit sum against an input and NEVER sees a 32-bit
 * carry: 0xffffffff + 1 gave C=0. AArch64 uses add2_i32 for every 32-bit
 * ADDS/CMN/ADCS, so zlib's build_tree loop ran off its heap -> AOSP crashes.)
 * Everything is computed on the wasm stack / a local before any output
 * register is written, so any aliasing of outputs and inputs is safe.
 */
static void tcg_wasm_out_zext32_r(TCGContext *s, TCGReg r)
{
    tcg_wasm_out_op_global_get_r(s, r);
    tcg_wasm_out_op_i64_const(s, 0xffffffffLL);
    tcg_wasm_out_op_i64_and(s);
}
static void tcg_wasm_out_addsub2_i32(TCGContext *s, bool is_sub, TCGReg retl, TCGReg reth,
                                     TCGReg al, TCGReg ah, TCGReg bl, TCGReg bh)
{
    /* low = zext(al) +/- zext(bl) -> TMP64_0 */
    tcg_wasm_out_zext32_r(s, al);
    tcg_wasm_out_zext32_r(s, bl);
    if (is_sub) {
        tcg_wasm_out_op_i64_sub(s);
    } else {
        tcg_wasm_out_op_i64_add(s);
    }
    tcg_wasm_out_op_local_set(s, TMP64_0_IDX);
    /* high = ah +/- bh +/- carry, carry = bit 32 of low (add) / bit 63 (sub: negative) */
    tcg_wasm_out_op_global_get_r(s, ah);
    tcg_wasm_out_op_global_get_r(s, bh);
    if (is_sub) {
        tcg_wasm_out_op_i64_sub(s);
    } else {
        tcg_wasm_out_op_i64_add(s);
    }
    tcg_wasm_out_op_local_get(s, TMP64_0_IDX);
    tcg_wasm_out_op_i64_const(s, is_sub ? 63 : 32);
    tcg_wasm_out_op_i64_shr_u(s);
    if (is_sub) {
        tcg_wasm_out_op_i64_sub(s);
    } else {
        tcg_wasm_out_op_i64_add(s);
    }
    tcg_wasm_out_op_global_set_r(s, reth);
    tcg_wasm_out_op_local_get(s, TMP64_0_IDX);
    tcg_wasm_out_op_global_set_r(s, retl);
}
static void tcg_out_add2(TCGContext *s, TCGOpcode opc, TCGReg retl, TCGReg reth,
                         TCGReg al, TCGReg ah, TCGReg bl, TCGReg bh)
{
    tcg_tci_out_op_rrrrrr(s, opc, retl, reth, al, ah, bl, bh);
    if (opc == INDEX_op_add2_i32) {
        tcg_wasm_out_addsub2_i32(s, false, retl, reth, al, ah, bl, bh);
    } else {
        tcg_wasm_out_add2(s, retl, reth, al, ah, bl, bh);
    }
}
static void tcg_out_sub2(TCGContext *s, TCGOpcode opc, TCGReg retl, TCGReg reth,
                         TCGReg al, TCGReg ah, TCGReg bl, TCGReg bh)
{
    tcg_tci_out_op_rrrrrr(s, opc, retl, reth, al, ah, bl, bh);
    if (opc == INDEX_op_sub2_i32) {
        tcg_wasm_out_addsub2_i32(s, true, retl, reth, al, ah, bl, bh);
    } else {
        tcg_wasm_out_sub2(s, retl, reth, al, ah, bl, bh);
    }
}
static void tcg_out_mulu2_i32(TCGContext *s, TCGOpcode opc, TCGReg retl, TCGReg reth, TCGReg arg1, TCGReg arg2)
{
    tcg_tci_out_op_rrrr(s, opc, retl, reth, arg1, arg2);
    tcg_wasm_out_mulu2_i32(s, retl, reth, arg1, arg2);
}
static void tcg_out_muls2_i32(TCGContext *s, TCGOpcode opc, TCGReg retl, TCGReg reth, TCGReg arg1, TCGReg arg2)
{
    tcg_tci_out_op_rrrr(s, opc, retl, reth, arg1, arg2);
    tcg_wasm_out_muls2_i32(s, retl, reth, arg1, arg2);
}

static void tcg_out_bswap16_i32(TCGContext *s, TCGOpcode opc, TCGReg dest, TCGReg src, int flags)
{
    tcg_tci_out_op_rr(s, opc, dest, src);
    if (flags & TCG_BSWAP_OS) {
        tcg_tci_out_op_rr(s, INDEX_op_ext16s_i32, dest, dest);
    }
    tcg_wasm_out_bswap16(s, dest, src, flags);
    if (flags & TCG_BSWAP_OS) {
        tcg_wasm_out_ext16s(s, TCG_TYPE_I32, dest, dest);
    }
}
static void tcg_out_bswap16_i64(TCGContext *s, TCGOpcode opc, TCGReg dest, TCGReg src, int flags)
{
    tcg_tci_out_op_rr(s, opc, dest, src);
    if (flags & TCG_BSWAP_OS) {
        tcg_tci_out_op_rr(s, INDEX_op_ext16s_i64, dest, dest);
    }
    tcg_wasm_out_bswap16(s, dest, src, flags);
    if (flags & TCG_BSWAP_OS) {
        tcg_wasm_out_ext16s(s, TCG_TYPE_I64, dest, dest);
    }
}

static void tcg_out_bswap32_i32(TCGContext *s, TCGOpcode opc, TCGReg dest, TCGReg src, int flags)
{
    tcg_tci_out_op_rr(s, opc, dest, src);
    tcg_wasm_out_bswap32(s, dest, src, flags);
}
static void tcg_out_bswap32_i64(TCGContext *s, TCGOpcode opc, TCGReg dest, TCGReg src, int flags)
{
    tcg_tci_out_op_rr(s, opc, dest, src);
    if (flags & TCG_BSWAP_OS) {
        tcg_tci_out_op_rr(s, INDEX_op_ext32s_i64, dest, dest);
    }
    tcg_wasm_out_bswap32(s, dest, src, flags);
    if (flags & TCG_BSWAP_OS) {
        tcg_wasm_out_ext32s(s, dest, dest);
    }
}
static void tcg_out_bswap64_i64(TCGContext *s, TCGOpcode opc, TCGReg dest, TCGReg src, int flags)
{
    tcg_tci_out_op_rr(s, opc, dest, src);
    tcg_wasm_out_bswap64(s, dest, src, flags);
}
static uint8_t tcg_tci_out_qemu_ldst(TCGContext *s, TCGOpcode opc, const TCGArg *args)
{
    TCGReg addr_reg = args[1];
    MemOpIdx oi = args[2];
    
    MemOp mopc = get_memop(oi);
    TCGAtomAlign aa = atom_and_align_for_opc(s, mopc, MO_ATOM_IFALIGN, false);
    unsigned a_mask = (1u << aa.align) - 1;

    int mem_index = get_mmuidx(oi);
    int fast_ofs = tlb_mask_table_ofs(s, mem_index);
    int mask_ofs = fast_ofs + offsetof(CPUTLBDescFast, mask);
    int table_ofs = fast_ofs + offsetof(CPUTLBDescFast, table);

    new_pool_l8(s, 20, (void*)cur_tci_ptr(s), 0,
                (TCGReg)args[0], (TCGReg)args[1], (TCGArg)args[2], (int32_t)a_mask, (int32_t)mask_ofs, (uint64_t)s->page_bits, s->page_mask, table_ofs);

    uint32_t insn = 0;
    insn = deposit32(insn, 0, 8, opc);
    tcg_tci_out32(s, insn);
}
static void tcg_out_qemu_ld(TCGContext *s, TCGOpcode opc, const TCGArg *args, bool is_64)
{
    bb_ldst_op_ptr = (const void *)cur_tci_ptr(s);
    tcg_tci_out_qemu_ldst(s, opc, args);
    tcg_wasm_out_qemu_ld(s, args, is_64);
}
static void tcg_out_qemu_st(TCGContext *s, TCGOpcode opc, const TCGArg *args, bool is_64)
{
    bb_ldst_op_ptr = (const void *)cur_tci_ptr(s);
    tcg_tci_out_qemu_ldst(s, opc, args);
    tcg_wasm_out_qemu_st(s, args, is_64);
}
/* args: address, MemOpIdx, env offset (tcg_gen_bb_ldst128_env) */
static void tcg_out_bb_ldst128(TCGContext *s, TCGOpcode opc, const TCGArg *args)
{
    bool is_ld = opc == INDEX_op_bb_ld128_env;
    TCGArg a[3] = { args[2], args[0], args[1] };
    uint8_t base;

    bb_ldst_op_ptr = (const void *)cur_tci_ptr(s);
    tcg_tci_out_qemu_ldst(s, opc, a);
    base = tcg_wasm_out_tlb_load(s, args[0], args[1], is_ld);
    MemOp size = get_memop(args[1]) & MO_SIZE;
    int32_t ofs = args[2];
    bool vc = wxc_v128_on() && wxc_cacheable(ofs, 16);
    if (is_ld && size != MO_128 && ofs == wasm32_xc_t0) {
        /* a memory operand: the rest of the scratch register does not matter */
        int e = -1, k = size == MO_64 ? WXC_F64 : WXC_F32;
        wxc_env(s);
        tcg_wasm_out_op_local_get(s, base);
        tcg_wasm_out_op_i32_wrap_i64(s);
        tcg_wasm_out_op_loadstore(s, wxc_load_op(k), 0, 0);
        if (vc) {
            wxc_kill(ofs, 16);
            e = wxc_alloc(k);
            tcg_wasm_out_op_local_tee(s, WXC_LOCAL(e));
        }
        tcg_wasm_out_op_loadstore(s, size == MO_64 ? 0x39 : 0x38, 0, (uint32_t)ofs);   /* f64 / f32.store */
        if (e >= 0) {
            wxc_set(e, ofs, k);
        } else if (wxc_on()) {
            wxc_kill(ofs, 16);
        }
        return;
    }
    if (is_ld && (vc || size != MO_128)) {
        int e = -1;
        wxc_env(s);
        tcg_wasm_out_op_local_get(s, base);
        tcg_wasm_out_op_i32_wrap_i64(s);
        wxc_simd_mem(s, size == MO_128 ? 0x00 : size == MO_64 ? 0x5d : 0x5c, 0);      /* v128.load, load64_zero, load32_zero */
        if (vc) {
            wxc_kill(ofs, 16);
            e = wxc_alloc(WXC_V128);
            tcg_wasm_out_op_local_tee(s, WXC_LOCAL(e));
        }
        wxc_simd_mem(s, 0x0b, ofs);
        if (e >= 0) {
            wxc_set(e, ofs, WXC_V128);
        } else if (wxc_on()) {
            wxc_kill(ofs, 16);
        }
        return;
    }
    if (!is_ld && vc) {
        tcg_wasm_out_op_local_get(s, base);
        tcg_wasm_out_op_i32_wrap_i64(s);
        wxc_push_v128(s, ofs);
        wxc_simd_mem(s, 0x0b, 0);
        return;
    }
    if (is_ld) {
        tcg_wasm_out_op_global_get_r_i32(s, TCG_AREG0);
        tcg_wasm_out_op_local_get(s, base);
        tcg_wasm_out_op_i32_wrap_i64(s);
    } else {
        tcg_wasm_out_op_local_get(s, base);
        tcg_wasm_out_op_i32_wrap_i64(s);
        tcg_wasm_out_op_global_get_r_i32(s, TCG_AREG0);
    }
    wfp_simd(s, 0x00);                                         /* v128.load */
    tcg_wasm_out_leb128_uint32_t(s, 0);
    tcg_wasm_out_leb128_uint32_t(s, is_ld ? 0 : args[2]);
    wfp_simd(s, 0x0b);                                         /* v128.store */
    tcg_wasm_out_leb128_uint32_t(s, 0);
    tcg_wasm_out_leb128_uint32_t(s, is_ld ? args[2] : 0);
    if (is_ld && wxc_on()) {
        wxc_kill(args[2], 16);
    }
}
/* args: env offsets to, from (tcg_gen_bb_mov128_env): a vector register copied */
static void tcg_out_bb_mov128(TCGContext *s, TCGOpcode opc, const TCGArg *args)
{
    int32_t to = args[0], from = args[1];

    tcg_tci_out32(s, deposit32(0, 0, 8, opc));
    tcg_tci_out32(s, to);
    tcg_tci_out32(s, from);
    if (!wxc_v128_on() || !wxc_cacheable(to, 16) || !wxc_cacheable(from, 16)) {
        for (int i = 0; i < 16; i += 8) {                       /* halves: they may have been stored as such */
            wxc_env(s);
            wxc_env(s);
            tcg_wasm_out_op_i64_load(s, 0, from + i);
            tcg_wasm_out_op_i64_store(s, 0, to + i);
        }
        if (wxc_on()) {
            wxc_kill(to, 16);
        }
        return;
    }
    wxc_kill(to, 16);
    wxc_env(s);
    wxc_push_v128(s, from);
    int e = wxc_alloc(WXC_V128);
    tcg_wasm_out_op_local_tee(s, WXC_LOCAL(e));
    wxc_simd_mem(s, 0x0b, to);
    wxc_set(e, to, WXC_V128);
    for (int k = WXC_F32; k <= WXC_F64; k++) {                  /* the float in it, too */
        int f = wxc_find_kind(from, k);
        if (f >= 0) {
            tcg_wasm_out_op_local_get(s, WXC_LOCAL(f));
            int n = wxc_alloc(k);
            tcg_wasm_out_op_local_set(s, WXC_LOCAL(n));
            wxc_set(n, to, k);
        }
    }
}
static void tcg_out_deposit_i32(TCGContext *s, TCGOpcode opc, TCGReg dest, TCGReg arg1, TCGReg arg2, int pos, int len)
{
    TCGArg max = opc == INDEX_op_deposit_i32 ? 32 : 64;
    tcg_tci_out_op_rrrbb(s, opc, dest, arg1, arg2, pos, len);
    tcg_wasm_out_deposit_i32(s, dest, arg1, arg2, pos, len);
}
static void tcg_out_deposit_i64(TCGContext *s, TCGOpcode opc, TCGReg dest, TCGReg arg1, TCGReg arg2, int pos, int len)
{
    TCGArg max = opc == INDEX_op_deposit_i32 ? 32 : 64;
    tcg_tci_out_op_rrrbb(s, opc, dest, arg1, arg2, pos, len);
    tcg_wasm_out_deposit_i64(s, dest, arg1, arg2, pos, len);
}
static void tcg_out_extract_i32(TCGContext *s, TCGOpcode opc, TCGReg dest, TCGReg arg1, int pos, int len)
{
    TCGArg max = tcg_op_defs[opc].flags & TCG_OPF_64BIT ? 64 : 32;
    tcg_tci_out_op_rrbb(s, opc, dest, arg1, pos, len);
    tcg_wasm_out_extract(s, dest, arg1, pos, len, TCG_TYPE_I32, false);
}
static void tcg_out_extract_i64(TCGContext *s, TCGOpcode opc, TCGReg dest, TCGReg arg1, int pos, int len)
{
    TCGArg max = tcg_op_defs[opc].flags & TCG_OPF_64BIT ? 64 : 32;
    tcg_tci_out_op_rrbb(s, opc, dest, arg1, pos, len);
    tcg_wasm_out_extract(s, dest, arg1, pos, len, TCG_TYPE_I64, false);
}
static void tcg_out_sextract_i32(TCGContext *s, TCGOpcode opc, TCGReg dest, TCGReg arg1, int pos, int len)
{
    TCGArg max = tcg_op_defs[opc].flags & TCG_OPF_64BIT ? 64 : 32;
    tcg_tci_out_op_rrbb(s, opc, dest, arg1, pos, len);
    tcg_wasm_out_extract(s, dest, arg1, pos, len, TCG_TYPE_I32, true);
}
static void tcg_out_sextract_i64(TCGContext *s, TCGOpcode opc, TCGReg dest, TCGReg arg1, int pos, int len)
{
    TCGArg max = tcg_op_defs[opc].flags & TCG_OPF_64BIT ? 64 : 32;
    tcg_tci_out_op_rrbb(s, opc, dest, arg1, pos, len);
    tcg_wasm_out_extract(s, dest, arg1, pos, len, TCG_TYPE_I64, true);
}
static void tcg_out_ext8s(TCGContext *s, TCGType type, TCGReg ret, TCGReg arg)
{
    tcg_tci_out_ext8s(s, type, ret, arg);
    tcg_wasm_out_ext8s(s, type, ret, arg);
}
static void tcg_out_ext16s(TCGContext *s, TCGType type, TCGReg ret, TCGReg arg)
{
    tcg_tci_out_ext16s(s, type, ret, arg);
    tcg_wasm_out_ext16s(s, type, ret, arg);
}
static void tcg_out_ext8u(TCGContext *s, TCGReg ret, TCGReg arg)
{
    tcg_tci_out_ext8u(s, ret, arg);
    tcg_wasm_out_ext8u(s, ret, arg);
}
static void tcg_out_ext16u(TCGContext *s, TCGReg ret, TCGReg arg)
{
    tcg_tci_out_ext16u(s, ret, arg);
    tcg_wasm_out_ext16u(s, ret, arg);
}
static void tcg_out_ext32s(TCGContext *s, TCGReg ret, TCGReg arg)
{
    tcg_tci_out_ext32s(s, ret, arg);
    tcg_wasm_out_ext32s(s, ret, arg);
}
static void tcg_out_ext32u(TCGContext *s, TCGReg ret, TCGReg arg)
{
    tcg_tci_out_ext32u(s, ret, arg);
    tcg_wasm_out_ext32u(s, ret, arg);
}
static void tcg_out_exts_i32_i64(TCGContext *s, TCGReg ret, TCGReg arg)
{
    tcg_tci_out_exts_i32_i64(s, ret, arg);
    tcg_wasm_out_exts_i32_i64(s, ret, arg);
}
static void tcg_out_extu_i32_i64(TCGContext *s, TCGReg ret, TCGReg arg)
{
    tcg_tci_out_extu_i32_i64(s, ret, arg);
    tcg_wasm_out_extu_i32_i64(s, ret, arg);
}

static void tcg_out_extrl_i64_i32(TCGContext *s, TCGReg rd, TCGReg rs)
{
    tcg_tci_out_extrl_i64_i32(s, rd, rs);
    tcg_wasm_out_extrl_i64_i32(s, rd, rs);
}

static bool tcg_out_mov(TCGContext *s, TCGType type, TCGReg ret, TCGReg arg)
{
    tcg_tci_out_mov(s, type, ret, arg);
    tcg_wasm_out_mov(s, type, ret, arg);
    return true;
}
static void tcg_out_movi(TCGContext *s, TCGType type,
                        TCGReg ret, tcg_target_long arg)
{
    tcg_tci_out_movi(s, type, ret, arg);
    tcg_wasm_out_movi(s, type, ret, arg);
}
static void tcg_out_addi_ptr(TCGContext *s, TCGReg rd, TCGReg rs,
                             tcg_target_long imm)
{
    g_assert_not_reached();
}
static bool tcg_out_xchg(TCGContext *s, TCGType type, TCGReg r1, TCGReg r2)
{
    return false;
}
static void tcg_out_exit_tb(TCGContext *s, uintptr_t arg)
{
    tcg_tci_out_exit_tb(s, arg);
    tcg_wasm_out_exit_tb(s, arg);
}
static void tcg_out_goto_tb(TCGContext *s, int which)
{
    tcg_tci_out_goto_tb(s, which);
    tcg_wasm_out_goto_tb(s, which);
}
static bool tcg_out_sti(TCGContext *s, TCGType type, TCGArg val,
                        TCGReg base, intptr_t ofs)
{
    return false;
}
static void tcg_out_call(TCGContext *s, const tcg_insn_unit *target,
                         const TCGHelperInfo *info)
{
    bb_ldst_op_ptr = (const void *)cur_tci_ptr(s);      /* tcg_wasm_out_div_inline */
    tcg_tci_out_call(s, target, info);
    tcg_wasm_out_call(s, target, info);
}

static void tcg_out_op(TCGContext *s, TCGOpcode opc,
                       const TCGArg args[TCG_MAX_OP_ARGS],
                       const int const_args[TCG_MAX_OP_ARGS])
{
    switch (opc) {
    case INDEX_op_goto_ptr:
        tcg_out_goto_ptr(s, opc, args[0]);
        break;
    case INDEX_op_br:
        tcg_out_br(s, opc, arg_label(args[0]));
        break;
    case INDEX_op_setcond_i32:
        tcg_out_setcond_i32(s, opc, args[3], args[0], args[1], args[2]);//
        break;
    case INDEX_op_setcond_i64:
        tcg_out_setcond_i64(s, opc, args[3], args[0], args[1], args[2]);//
        break;
    case INDEX_op_movcond_i32:
        tcg_out_movcond_i32(s, opc, args[5], args[0], args[1], args[2], args[3], args[4]);//
        break;
    case INDEX_op_movcond_i64:
        tcg_out_movcond_i64(s, opc, args[5], args[0], args[1], args[2], args[3], args[4]);//
        break;
    case INDEX_op_ld_i64:
        tcg_out_ld(s, TCG_TYPE_I64, args[0], args[1], args[2]);
        break;
    case INDEX_op_ld8s_i32:
    case INDEX_op_ld8s_i64:
        tcg_out_ld8s(s, opc, TCG_TYPE_I64, args[0], args[1], args[2]);
        break;
    case INDEX_op_ld8u_i32:
    case INDEX_op_ld8u_i64:
        tcg_out_ld8u(s, opc, TCG_TYPE_I64, args[0], args[1], args[2]);
        break;
    case INDEX_op_ld16s_i32:
    case INDEX_op_ld16s_i64:
        tcg_out_ld16s(s, opc, TCG_TYPE_I64, args[0], args[1], args[2]);
        break;
    case INDEX_op_ld16u_i32:
    case INDEX_op_ld16u_i64:
        tcg_out_ld16u(s, opc, TCG_TYPE_I64, args[0], args[1], args[2]);
        break;
    case INDEX_op_ld32u_i64:
        tcg_out_ld32u(s, opc, TCG_TYPE_I64, args[0], args[1], args[2]);
        break;
    case INDEX_op_ld_i32:
    case INDEX_op_ld32s_i64:
        tcg_out_ld32s(s, opc, TCG_TYPE_I64, args[0], args[1], args[2]);
        break;
    case INDEX_op_st_i64:
        tcg_out_st(s, TCG_TYPE_I64, args[0], args[1], args[2]);
        break;
    case INDEX_op_st8_i32:
    case INDEX_op_st8_i64:
        tcg_out_st8(s, opc, TCG_TYPE_I64, args[0], args[1], args[2]);
        break;
    case INDEX_op_st16_i32:
    case INDEX_op_st16_i64:
        tcg_out_st16(s, opc, TCG_TYPE_I64, args[0], args[1], args[2]);
        break;
    case INDEX_op_st_i32:
    case INDEX_op_st32_i64:
        tcg_out_st32(s, opc, TCG_TYPE_I64, args[0], args[1], args[2]);
        break;
    case INDEX_op_add_i32:
    case INDEX_op_add_i64:
        tcg_out_i64_calc_add(s, opc, args[0], args[1], args[2]);
        break;
    case INDEX_op_sub_i32:
    case INDEX_op_sub_i64:
        tcg_out_i64_calc_sub(s, opc, args[0], args[1], args[2]);
        break;
    case INDEX_op_mul_i32:
    case INDEX_op_mul_i64:
        tcg_out_i64_calc_mul(s, opc, args[0], args[1], args[2]);
        break;
    case INDEX_op_and_i32:
    case INDEX_op_and_i64:
        tcg_out_i64_calc_and(s, opc, args[0], args[1], args[2]);
        break;
    case INDEX_op_or_i32:
    case INDEX_op_or_i64:
        tcg_out_i64_calc_or(s, opc, args[0], args[1], args[2]);
        break;
    case INDEX_op_xor_i32:
    case INDEX_op_xor_i64:
        tcg_out_i64_calc_xor(s, opc, args[0], args[1], args[2]);
        break;
    case INDEX_op_shl_i32:
        tcg_out_shl(s, opc, TCG_TYPE_I32, args[0], args[1], args[2]);
        break;
    case INDEX_op_shl_i64:
        tcg_out_shl(s, opc, TCG_TYPE_I64, args[0], args[1], args[2]);
        break;
    case INDEX_op_shr_i32:
        tcg_out_shr_u(s, opc, TCG_TYPE_I32, args[0], args[1], args[2]);
        break;
    case INDEX_op_shr_i64:
        tcg_out_shr_u(s, opc, TCG_TYPE_I64, args[0], args[1], args[2]);
        break;
    case INDEX_op_sar_i32:
        tcg_out_shr_s(s, opc, TCG_TYPE_I32, args[0], args[1], args[2]);
        break;
    case INDEX_op_sar_i64:
        tcg_out_shr_s(s, opc, TCG_TYPE_I64, args[0], args[1], args[2]);
        break;
    case INDEX_op_rotl_i32:
        tcg_out_i32_rotl(s, opc, args[0], args[1], args[2]);
        break;
    case INDEX_op_rotl_i64:
        tcg_out_i64_calc_rotl(s, opc, args[0], args[1], args[2]);
        break;
    case INDEX_op_rotr_i32:
        tcg_out_i32_rotr(s, opc, args[0], args[1], args[2]);
        break;
    case INDEX_op_rotr_i64:
        tcg_out_i64_calc_rotr(s, opc, args[0], args[1], args[2]);
        break;
    case INDEX_op_div_i32:
        tcg_out_i64_calc_div_s(s, opc, TCG_TYPE_I32, args[0], args[1], args[2]);
        break;
    case INDEX_op_div_i64:
        tcg_out_i64_calc_div_s(s, opc, TCG_TYPE_I64, args[0], args[1], args[2]);
        break;
    case INDEX_op_divu_i32:
        tcg_out_i64_calc_div_u(s, opc, TCG_TYPE_I32, args[0], args[1], args[2]);
        break;
    case INDEX_op_divu_i64:
        tcg_out_i64_calc_div_u(s, opc, TCG_TYPE_I64, args[0], args[1], args[2]);
        break;
    case INDEX_op_rem_i32:
        tcg_out_i64_calc_rem_s(s, opc, TCG_TYPE_I32, args[0], args[1], args[2]);
        break;
    case INDEX_op_rem_i64:
        tcg_out_i64_calc_rem_s(s, opc, TCG_TYPE_I64, args[0], args[1], args[2]);
        break;
    case INDEX_op_remu_i32:
        tcg_out_i64_calc_rem_u(s, opc, TCG_TYPE_I32, args[0], args[1], args[2]);
        break;
    case INDEX_op_remu_i64:
        tcg_out_i64_calc_rem_u(s, opc, TCG_TYPE_I64, args[0], args[1], args[2]);
        break;
    case INDEX_op_andc_i32:
    case INDEX_op_andc_i64:
        tcg_out_andc(s, opc, args[0], args[1], args[2]);
        break;
    case INDEX_op_orc_i32:
    case INDEX_op_orc_i64:
        tcg_out_orc(s, opc, args[0], args[1], args[2]);
        break;
    case INDEX_op_eqv_i32:
    case INDEX_op_eqv_i64:
        tcg_out_eqv(s, opc, args[0], args[1], args[2]);
        break;
    case INDEX_op_nand_i32:
    case INDEX_op_nand_i64:
        tcg_out_nand(s, opc, args[0], args[1], args[2]);
        break;
    case INDEX_op_nor_i32:
    case INDEX_op_nor_i64:
        tcg_out_nor(s, opc, args[0], args[1], args[2]);
        break;
    case INDEX_op_clz_i32:
        tcg_out_clz32(s, opc, args[0], args[1], args[2]);
        break;
    case INDEX_op_clz_i64:
        tcg_out_clz64(s, opc, args[0], args[1], args[2]);
        break;
    case INDEX_op_ctz_i32:
        tcg_out_ctz32(s, opc, args[0], args[1], args[2]);
        break;
    case INDEX_op_ctz_i64:
        tcg_out_ctz64(s, opc, args[0], args[1], args[2]);
        break;
    case INDEX_op_brcond_i32:
        tcg_out_brcond_i32(s, opc, args[2], args[0], args[1], arg_label(args[3]));
        break;
    case INDEX_op_brcond_i64:
        tcg_out_brcond_i64(s, opc, args[2], args[0], args[1], arg_label(args[3]));
        break;
    case INDEX_op_neg_i32:
    case INDEX_op_neg_i64:
        tcg_out_neg(s, opc, args[0], args[1]);
        break;
    case INDEX_op_not_i32:
    case INDEX_op_not_i64:
        tcg_out_not(s, opc, args[0], args[1]);
        break;
    case INDEX_op_ctpop_i32:   /* 1 output, 1 input: args[0] = dest, args[1] = src */
        tcg_out_ctpop_i32(s, opc, args[0], args[1]);
        break;
    case INDEX_op_ctpop_i64:
        tcg_out_ctpop_i64(s, opc, args[0], args[1]);
        break;
    case INDEX_op_add2_i32:
    case INDEX_op_add2_i64:
        tcg_out_add2(s, opc, args[0], args[1], args[2], args[3], args[4], args[5]);
        break;
    case INDEX_op_sub2_i32:
    case INDEX_op_sub2_i64:
        tcg_out_sub2(s, opc, args[0], args[1], args[2], args[3], args[4], args[5]);
        break;
    case INDEX_op_qemu_ld_a32_i32:
    case INDEX_op_qemu_ld_a64_i32:
        tcg_out_qemu_ld(s, opc, args, false);
        break;
    case INDEX_op_qemu_st_a32_i32:
    case INDEX_op_qemu_st_a64_i32:
        tcg_out_qemu_st(s, opc, args, false);
        break;
    case INDEX_op_bb_ld128_env:
    case INDEX_op_bb_st128_env:
        tcg_out_bb_ldst128(s, opc, args);
        break;
    case INDEX_op_bb_mov128_env:
        tcg_out_bb_mov128(s, opc, args);
        break;
    case INDEX_op_qemu_ld_a32_i64:
    case INDEX_op_qemu_ld_a64_i64:
        tcg_out_qemu_ld(s, opc, args, true);
        break;
    case INDEX_op_qemu_st_a32_i64:
    case INDEX_op_qemu_st_a64_i64:
        tcg_out_qemu_st(s, opc, args, true);
        break;
    case INDEX_op_extrl_i64_i32:
        tcg_out_extrl_i64_i32(s, args[0], args[1]);
        break;
    case INDEX_op_mb:
        /* The interpreter orders its stores itself (tci_qemu_st) and only runs the guest's own barriers. */
        if (!(bb_tci_fuse & 1) || (args[0] & BB_BAR_GUEST)) {
            tcg_tci_out_op_v(s, opc);
        }
        if (bb_tso && (args[0] & (BB_BAR_GUEST | BB_BAR_ACCESS))) {
            tcg_wasm_out8(s, 0xfe); // atomic.fence
            tcg_wasm_out8(s, 0x03);
            tcg_wasm_out8(s, 0x00);
        } else {
            tcg_wasm_out8(s, 0x01); // nop
        }
        break;
    case INDEX_op_extract_i32:
        tcg_out_extract_i32(s, opc, args[0], args[1], args[2], args[3]);
        break;
    case INDEX_op_extract_i64:
        tcg_out_extract_i64(s, opc, args[0], args[1], args[2], args[3]);
        break;
    case INDEX_op_sextract_i32:
        tcg_out_sextract_i32(s, opc, args[0], args[1], args[2], args[3]);
        break;
    case INDEX_op_sextract_i64:
        tcg_out_sextract_i64(s, opc, args[0], args[1], args[2], args[3]);
        break;
    case INDEX_op_deposit_i32:
        tcg_out_deposit_i32(s, opc, args[0], args[1], args[2], args[3], args[4]);
        break;
    case INDEX_op_deposit_i64:
        tcg_out_deposit_i64(s, opc, args[0], args[1], args[2], args[3], args[4]);
        break;
    case INDEX_op_bswap16_i32:
        tcg_out_bswap16_i32(s, opc, args[0], args[1], args[2]);
        break;
    case INDEX_op_bswap16_i64:
        tcg_out_bswap16_i64(s, opc, args[0], args[1], args[2]);
        break;
    case INDEX_op_bswap32_i32:
        tcg_out_bswap32_i32(s, opc, args[0], args[1], args[2]);
        break;
    case INDEX_op_bswap32_i64:
        tcg_out_bswap32_i64(s, opc, args[0], args[1], args[2]);
        break;
    case INDEX_op_bswap64_i64:
        tcg_out_bswap64_i64(s, opc, args[0], args[1], args[2]);
        break;
    case INDEX_op_muls2_i32:
        tcg_out_muls2_i32(s, opc, args[0], args[1], args[2], args[3]);
        break;
    case INDEX_op_mulu2_i32:
        tcg_out_mulu2_i32(s, opc, args[0], args[1], args[2], args[3]);
        break;
    default:
        g_assert_not_reached();
        break;
    }
    return;
}

void tcg_out_init() {
    bootbox_tune_init();
    current_label_pos = 0;
    env_cached = false;
    regs_written = 0;
    wasm_fp_locals = false;
    bb_rpatch_n = 0;
    bb_rpatch_overflow = false;
    bb_ind_pending = 0;
    wasm_xc_locals = false;
    memset(wxc_rs_idx, -1, sizeof(wxc_rs_idx));
    wxc_reset();
}

/* Test if a constant matches the constraint. */
static bool tcg_target_const_match(int64_t val, TCGType type, int ct, int vece)
{
    return ct & TCG_CT_CONST;
}

static void tcg_out_tb_start(TCGContext *s)
{
    bb_tci_last_movi = NULL;
    bb_tci_last_ld64 = NULL;
    bb_tci_last_ld32 = bb_tci_last_st64 = bb_tci_last_add = bb_tci_last_head = NULL;
    /* nothing to do */
}

bool tcg_target_has_memory_bswap(MemOp memop)
{
    return false;
}

static void tcg_target_init(TCGContext *s)
{
    /* The current code uses uint8_t for tcg operations. */
    tcg_debug_assert(tcg_op_defs_max <= UINT8_MAX);

    /* Registers available for 32 bit operations. */
    tcg_target_available_regs[TCG_TYPE_I64] = BIT(TCG_TARGET_NB_REGS) - 1;
    tcg_target_available_regs[TCG_TYPE_I32] = BIT(TCG_TARGET_NB_REGS) - 1;
    /*
     * The interpreter "registers" are in the local stack frame and
     * cannot be clobbered by the called helper functions.  However,
     * the interpreter assumes a 64-bit return value and assigns to
     * the return value registers.
     */
    tcg_target_call_clobber_regs =
        MAKE_64BIT_MASK(TCG_REG_R0, 128 / TCG_TARGET_REG_BITS);

    s->reserved_regs = 0;
    tcg_regset_set_reg(s->reserved_regs, TCG_REG_TMP);
    tcg_regset_set_reg(s->reserved_regs, TCG_REG_CALL_STACK);

    /* The call arguments come first, followed by the temp storage. */
    tcg_set_frame(s, TCG_REG_CALL_STACK, TCG_STATIC_CALL_ARGS_SIZE,
                  TCG_STATIC_FRAME_SIZE);
}

/* Generate global QEMU prologue and epilogue code. */
static inline void tcg_target_qemu_prologue(TCGContext *s)
{
}
