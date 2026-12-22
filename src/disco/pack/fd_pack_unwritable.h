#ifndef HEADER_fd_src_disco_pack_fd_pack_unwritable_h
#define HEADER_fd_src_disco_pack_fd_pack_unwritable_h

/* Table of special addresses that are not allowed to be written to.  We
   immediately reject and refuse to pack any transaction that tries to
   write to one of these accounts.  Because we reject any writes to any
   of these accounts, we actually don't need to track reads of them
   either.  This is nice, because fd_map_dynamic requires a null address
   that we promise never to insert.  The zero address is a sysvar, so
   now we meet that part of the fd_map_dynamic contract.

   PEBBLE: the one round account (FD_PACK_PEBBLE_ONE_ROUND_ACCT) and the
   first round account (FD_PACK_PEBBLE_FIRST_ROUND_ACCT) are in the
   table too: writing them is rejected (with its own reason, see
   validate_transaction), so no read of them needs tracking either.

   PEBBLE round marker: so are the round accounts (see
   fd_pack_round_marker.h), which transactions may read to name a round
   but not write.  They are too many for the table, which is therefore
   fd_pack_unwritable_fixed: fd_pack_unwritable_contains, below, covers
   both. */

#include "fd_pack_round_marker.h"

#define MAP_PERFECT_NAME      fd_pack_unwritable_fixed
#define MAP_PERFECT_LG_TBL_SZ 6
#define MAP_PERFECT_T         fd_acct_addr_t
#define MAP_PERFECT_HASH_C    2785971288U
#define MAP_PERFECT_KEY       b
#define MAP_PERFECT_KEY_T     fd_acct_addr_t const *
#define MAP_PERFECT_ZERO_KEY  (0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0)
#define MAP_PERFECT_COMPLEX_KEY 1
#define MAP_PERFECT_KEYS_EQUAL(k1,k2) (!memcmp( (k1), (k2), 32UL ))

/* PEBBLE: 33 keys do not fit in 32 slots.  In 64 slots, the normal hash
   function works, one multiply. */
#define PERFECT_HASH( u ) (((MAP_PERFECT_HASH_C*(u))>>26)&0x3FU)

#define MAP_PERFECT_HASH_PP( a00,a01,a02,a03,a04,a05,a06,a07,a08,a09,a10,a11,a12,a13,a14,a15, \
                             a16,a17,a18,a19,a20,a21,a22,a23,a24,a25,a26,a27,a28,a29,a30,a31) \
                                          PERFECT_HASH( (a13 | (a14<<8) | (a15<<16) | (a16<<24)) )
#define MAP_PERFECT_HASH_R( ptr ) PERFECT_HASH( fd_uint_load_4( (uchar const *)ptr->b + 13UL ) )

/* This list is what Agave's is_maybe_writable contains as of the
   activation of 8U4skmMVnF6k2kMvrWbQuRUT3qQSiTYpSjqmhmgfthZu (Feb 14,
   2025 for mainnet). */

/* Sysvars */
#define MAP_PERFECT_0  ( SYSVAR_CLOCK_ID          ),
#define MAP_PERFECT_1  ( SYSVAR_EPOCH_REWARDS_ID  ),
#define MAP_PERFECT_2  ( SYSVAR_EPOCH_SCHED_ID    ),
#define MAP_PERFECT_3  ( SYSVAR_FEES_ID           ),
#define MAP_PERFECT_4  ( SYSVAR_INSTRUCTIONS_ID   ),
#define MAP_PERFECT_5  ( SYSVAR_LAST_RESTART_ID   ),
#define MAP_PERFECT_6  ( SYSVAR_RECENT_BLKHASH_ID ),
#define MAP_PERFECT_7  ( SYSVAR_RENT_ID           ),
#define MAP_PERFECT_8  ( SYSVAR_REWARDS_ID        ),
#define MAP_PERFECT_9  ( SYSVAR_SLOT_HASHES_ID    ),
#define MAP_PERFECT_10 ( SYSVAR_SLOT_HIST_ID      ),
#define MAP_PERFECT_11 ( SYSVAR_STAKE_HIST_ID     ),
#define MAP_PERFECT_12 ( SYSVAR_PROG_ID           ),

/* Programs */
#define MAP_PERFECT_13 ( ADDR_LUT_PROG_ID         ),
#define MAP_PERFECT_14 ( BPF_LOADER_2_PROG_ID     ),
#define MAP_PERFECT_15 ( BPF_LOADER_1_PROG_ID     ),
#define MAP_PERFECT_16 ( BPF_UPGRADEABLE_PROG_ID  ),
#define MAP_PERFECT_17 ( COMPUTE_BUDGET_PROG_ID   ),
#define MAP_PERFECT_18 ( CONFIG_PROG_ID           ),
#define MAP_PERFECT_19 ( ED25519_SV_PROG_ID       ),
#define MAP_PERFECT_20 ( FEATURE_ID               ),
#define MAP_PERFECT_21 ( LOADER_V4_PROG_ID        ),
#define MAP_PERFECT_22 ( KECCAK_SECP_PROG_ID      ),
#define MAP_PERFECT_23 ( SECP256R1_PROG_ID        ),
#define MAP_PERFECT_24 ( STAKE_CONFIG_PROG_ID     ),
#define MAP_PERFECT_25 ( STAKE_PROG_ID            ),
#define MAP_PERFECT_26 ( SYS_PROG_ID              ), /* Do not remove. See above. */
#define MAP_PERFECT_27 ( VOTE_PROG_ID             ),
#define MAP_PERFECT_28 ( ZK_EL_GAMAL_PROG_ID      ),
#define MAP_PERFECT_29 ( ZK_TOKEN_PROG_ID         ),
#define MAP_PERFECT_30 ( NATIVE_LOADER_ID         ),

/* PEBBLE: not in Agave's list, see FD_PACK_PEBBLE_ONE_ROUND_ACCT and
   FD_PACK_PEBBLE_FIRST_ROUND_ACCT */
#define MAP_PERFECT_31 ( FD_PACK_PEBBLE_ONE_ROUND_ACCT_ID   ),
#define MAP_PERFECT_32 ( FD_PACK_PEBBLE_FIRST_ROUND_ACCT_ID ),

#include "../../util/tmpl/fd_map_perfect.c"

#undef PERFECT_HASH

/* fd_pack_unwritable_contains returns 1 if pack rejects the
   transactions that write the address at addr, and so tracks no use of
   it: an address of the table above, or one that starts like a round
   account. */

static inline int
fd_pack_unwritable_contains( fd_acct_addr_t const * addr ) {
  return fd_pack_unwritable_fixed_contains( addr ) || fd_pack_round_acct_has_prefix( addr->b );
}

#endif /* HEADER_fd_src_disco_pack_fd_pack_unwritable_h */
