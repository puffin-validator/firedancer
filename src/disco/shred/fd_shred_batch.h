#ifndef HEADER_fd_src_disco_shred_fd_shred_batch_h
#define HEADER_fd_src_disco_shred_fd_shred_batch_h

#include "../../util/fd_util_base.h"
#include "../shred/fd_shredder.h"

/* The shred tile partitions a block into batches of microblocks, and
   it partitions each batch into fixed-size FEC sets, with 32 data
   shreds and 32 parity shreds each.  Each batch is made up of an
   integer number of microblocks, which means that no microblock can
   cross the batch boundary, and that the last FEC set may need to be
   padded with 0s.  Since padding completes the payload of the last
   FEC set in the batch, and does not impact the batch itself, no FEC
   set can contain only padding.
   The number of FEC sets per batch is limited only by block-level
   limits, so the larger the value, the less relative padding overhead
   in every batch.  However, the larger the value, the longer it takes
   before the tile can start generating and sending FEC sets, unless
   you use some strange speculative tricks, which we do not use.
   Assuming n batches in a given block, the (upper-limit) quantity of
   FEC sets is determined by FD_SHRED_BATCH_FEC_SETS_WMARK for the
   first n-1 batches, and by FD_SHRED_BATCH_FEC_SETS_MAX for the last
   batch.  This is needed because when the microblock completing the
   block is received, we include it in the current batch irrespective
   of how full the batch might be.  The diagrams below (not at scale)
   show 2 FEC sets before the watermark (W), which indicates where to
   close the current batch, as well as 2 extra FEC sets available for
   the last batch in the block.

   PEBBLE: the watermark is 1 FEC set instead of 2, so that a batch is
   sent as soon as possible, and there are 3 extra FEC sets instead of
   2, so that FD_SHRED_BATCH_FEC_SETS_MAX, and every buffer and pool
   sized from it, keeps upstream's value of 4.  A batch needs at most
   1+2 FEC sets.

     Normal: (to be deprecated)
       +------------+------------+~~~~~~~~~~~+~~~~~~~~~~~~+
       |   FEC_set  |   FEC_set (W)    extra |      extra |
       +------------+------------+~~~~~~~~~~~+~~~~~~~~~~~~+

     Chained: (first n-1 batches)
       +-----------+-----------+~~~~~~~~~~+~~~~~~~~~~~+
       |   FEC_set |  FEC_set (W)   extra |     extra |
       +-----------+-----------+~~~~~~~~~~+~~~~~~~~~~~+


   In the current version, all n batches are chained.  In order to size
   the region labeled extra, we need to consider the worst case
   scenario: we have buffered W-1 bytes using the chained watermark,
   when a max-size microblock arrives indicating it is the last in the
   block.  This situation can only happen when running in low-power
   mode, because otherwise the last microblock would be a tick, which is
   small, but it does not seem to be worth plumbing in that sort of
   logic just to save a little memory that would not pollute cache
   anyway.

   Note that this payload reduction does not affect normal FEC sets,
   which are scheduled to be deprecated at some point (TODO). */
#define FD_SHRED_BATCH_FEC_SETS_WMARK ( 1UL ) /* PEBBLE: 2 upstream */
#define FD_SHRED_BATCH_FEC_SETS_EXTRA ( 3UL ) /* PEBBLE: 2 upstream */
/* FD_SHRED_BATCH_FEC_SETS_MAX affects the value of STEM_BURST inside
   the shred tile (refer to its calculation for details). */
#define FD_SHRED_BATCH_FEC_SETS_MAX   ( FD_SHRED_BATCH_FEC_SETS_WMARK + FD_SHRED_BATCH_FEC_SETS_EXTRA )
FD_STATIC_ASSERT( ( FD_SHRED_BATCH_FEC_SETS_EXTRA * FD_SHREDDER_NORMAL_FEC_SET_PAYLOAD_SZ   ) >= ( FD_POH_SHRED_MTU ), FD_SHRED_BATCH_FEC_SETS_EXTRA );
FD_STATIC_ASSERT( ( FD_SHRED_BATCH_FEC_SETS_EXTRA * FD_SHREDDER_CHAINED_FEC_SET_PAYLOAD_SZ  ) >= ( FD_POH_SHRED_MTU ), FD_SHRED_BATCH_FEC_SETS_EXTRA );

/* FD_SHRED_BATCH_WMARK: Following along the lines of dcache, batch
   microblocks until either the slot ends or the batch would exceed
   the corresponding watermark.  Only when the received microblock
   completes the block is the batch allowed to go beyond the given
   watermark, since all remaining FEC sets need to be generated and
   forwarded at once.  The watermark is relative to the beginning
   of the payload in the pending batch buffer (i.e. excluding the
   8 bytes needed for microblock_cnt in the batch header). */
#define FD_SHRED_BATCH_WMARK_NORMAL   ( FD_SHRED_BATCH_FEC_SETS_WMARK * FD_SHREDDER_NORMAL_FEC_SET_PAYLOAD_SZ   - 8UL )
#define FD_SHRED_BATCH_WMARK_CHAINED  ( FD_SHRED_BATCH_FEC_SETS_WMARK * FD_SHREDDER_CHAINED_FEC_SET_PAYLOAD_SZ  - 8UL )
/* Validate watermark payload capacity.  It must support at least
   FD_POH_SHRED_MTU bytes.  Prefer > to >= as a safety margin, to
   avoid any dependency on how we determine later on if the batch
   would exceed the watermark. */
FD_STATIC_ASSERT( ( FD_SHRED_BATCH_WMARK_NORMAL   ) > ( FD_POH_SHRED_MTU ), FD_SHRED_BATCH_WMARK_NORMAL   );
FD_STATIC_ASSERT( ( FD_SHRED_BATCH_WMARK_CHAINED  ) > ( FD_POH_SHRED_MTU ), FD_SHRED_BATCH_WMARK_CHAINED  );

/* There are two different raw buffer sizes depending on the FEC
   set type: normal and chained (see fd_shredder.h for further details).
   In order to support all three, we allocate the largest of them (i.e.
   normal).  TODO once normal FEC sets have been deprecated, replace
   NORMAL with CHAINED payload size in the calculation of
   FD_SHRED_BATCH_RAW_BUF_SZ below. */
#define FD_SHRED_BATCH_RAW_BUF_SZ     ( FD_SHRED_BATCH_FEC_SETS_MAX * FD_SHREDDER_NORMAL_FEC_SET_PAYLOAD_SZ )
/* Validate batch raw buffer size. */
FD_STATIC_ASSERT( ( FD_SHRED_BATCH_RAW_BUF_SZ ) >= ( FD_SHRED_BATCH_WMARK_NORMAL   + FD_POH_SHRED_MTU ), FD_SHRED_BATCH_RAW_BUF_SZ );
FD_STATIC_ASSERT( ( FD_SHRED_BATCH_RAW_BUF_SZ ) >= ( FD_SHRED_BATCH_WMARK_CHAINED  + FD_POH_SHRED_MTU ), FD_SHRED_BATCH_RAW_BUF_SZ );

/* FD_SHRED_BATCH_BLOCK_DATA_SZ_MAX is a conservative compile-time
   bound on entry bytes in a FD_SHRED_BLK_MAX-shred block
   (FD_FEC_BLK_MAX chained FEC sets).  It subtracts worst-case padding
   of about half the payload, 8-byte batch headers, and two FEC sets for
   Alpenglow block components.  Pack does not use this as its per-slot
   cap; that is fd_shred_batch_pack_data_max at become-leader.  This
   macro is the pre-leader default (FD_PACK_MAX_DATA_PER_BLOCK) and
   sizes skipped-tick buffers. */
FD_STATIC_ASSERT( ( FD_SHRED_BATCH_FEC_SETS_MAX ) == ( 4UL ), FD_SHRED_BATCH_FEC_SETS_MAX );
#define FD_SHRED_BATCH_BLOCK_DATA_OHEAD  ( (FD_FEC_BLK_MAX/2UL) * FD_SHREDDER_CHAINED_FEC_SET_PAYLOAD_SZ + 8192UL + 8192UL )
FD_STATIC_ASSERT( ( FD_SHRED_BATCH_BLOCK_DATA_OHEAD ) < ( FD_FEC_BLK_MAX * FD_SHREDDER_CHAINED_FEC_SET_PAYLOAD_SZ ), FD_SHRED_BATCH_BLOCK_DATA_OHEAD );
#define FD_SHRED_BATCH_BLOCK_DATA_SZ_MAX ( (FD_FEC_BLK_MAX-2UL) * FD_SHREDDER_CHAINED_FEC_SET_PAYLOAD_SZ - FD_SHRED_BATCH_BLOCK_DATA_OHEAD )

/* Minimum data shreds for a nonzero pack budget with one transaction
   per microblock: 1 first + 2 last + 2 reserved + 2 middle FEC sets.
   PEBBLE: 1+3+2+2 upstream.  Here one middle FEC set is not enough:
   the pack tile keeps FD_SHREDDER_CHAINED_FEC_SET_PAYLOAD_SZ bytes of
   the budget for the padding of flushes, which is more than the entry
   bytes one middle FEC set counts for. */
#define FD_SHRED_BATCH_PACK_MIN_SHREDS (7UL * FD_FEC_SHRED_CNT)

/* fd_shred_batch_pack_data_max: how many entry bytes (microblock
   headers + txn payloads, excluding empty ticks) pack can emit in a
   slot without producing more than slot_max_data_shreds.

   max_microblock_sz is the largest pack-produced entry: the 48-byte
   entry header plus (max txns per microblock)*FD_TPU_MTU.

   We shred by filling a batch until the next microblock would not
   fit in FD_SHRED_BATCH_FEC_SETS_WMARK (W) chained FEC sets
   (WMARK_CHAINED = W*C-8 payload bytes; PEBBLE: W is 1, 2 upstream),
   then padding out that batch:
     - The first microblock of a slot is flushed immediately, using
       ceil( (8+max_microblock_sz)/C ) FEC sets.
     - Each later closed batch holds at least
       WMARK_CHAINED-max_microblock_sz entry bytes and uses W FEC sets.
     - The last batch is the leftover (at most wmark) plus the
       completing microblock:
       ceil( (wmark + 8 + max_microblock_sz) / C ).  Production
       finishes on an empty tick; low-power can finish on a
       max-size microblock.

   Tick entries are not included.  An Alpenglow block's only tick is
   its closing alpentick, which the last batch's FEC sets cover.
   Returns 0 if the shred budget cannot cover the reserved FEC sets. */
FD_FN_CONST static inline ulong
fd_shred_batch_pack_data_max( ulong slot_max_data_shreds,
                              ulong max_microblock_sz ) {
  ulong const C     = FD_SHREDDER_CHAINED_FEC_SET_PAYLOAD_SZ;
  ulong const wmark = FD_SHRED_BATCH_WMARK_CHAINED; /* W*C - 8 */

  if( FD_UNLIKELY( max_microblock_sz>=wmark ) ) return 0UL;

  ulong fec_set_cnt          = slot_max_data_shreds / 32UL;
  ulong first_batch_fec_cnt  = ( 8UL + max_microblock_sz + C - 1UL ) / C;
  ulong last_batch_fec_cnt   = ( wmark + 8UL + max_microblock_sz + C - 1UL ) / C;
  if( FD_UNLIKELY( fec_set_cnt<first_batch_fec_cnt+last_batch_fec_cnt+2UL ) ) return 0UL;

  ulong middle_batch_fec_cnt = fec_set_cnt - first_batch_fec_cnt - last_batch_fec_cnt - 2UL;
  ulong min_batch            = wmark - max_microblock_sz;
  return ( middle_batch_fec_cnt / FD_SHRED_BATCH_FEC_SETS_WMARK ) * min_batch; /* W FEC per batch */
}

/* PEBBLE: fd_shred_batch_pack_data_left is
   fd_shred_batch_pack_data_max for the rest of a slot: how many more
   entry bytes pack can emit without producing more than
   slot_max_data_shreds, once data_shreds_used data shreds of the slot
   have been produced.  All of them must belong to closed batches, with
   no entry waiting in the pending one.

   What the shreds produced hold no longer matters.  The rest of the
   block is counted at the worst case, as
   fd_shred_batch_pack_data_max does for the whole of it: each FEC set
   left holds min_batch entry bytes, except those of the last batch and
   the 2 reserved ones.  The first batch is among the FEC sets used as
   soon as there is one, so this is fd_shred_batch_pack_data_max with
   no shred used, and with the first FEC set only.
   Returns 0 if the shreds left cannot cover the reserved FEC sets. */
FD_FN_CONST static inline ulong
fd_shred_batch_pack_data_left( ulong slot_max_data_shreds,
                               ulong max_microblock_sz,
                               ulong data_shreds_used ) {
  ulong const C     = FD_SHREDDER_CHAINED_FEC_SET_PAYLOAD_SZ;
  ulong const wmark = FD_SHRED_BATCH_WMARK_CHAINED; /* W*C - 8 */

  if( FD_UNLIKELY( max_microblock_sz>=wmark ) ) return 0UL;

  ulong fec_set_cnt          = slot_max_data_shreds / 32UL;
  ulong first_batch_fec_cnt  = ( 8UL + max_microblock_sz + C - 1UL ) / C;
  ulong last_batch_fec_cnt   = ( wmark + 8UL + max_microblock_sz + C - 1UL ) / C;
  ulong used_fec_cnt         = fd_ulong_max( data_shreds_used/32UL + (ulong)!!(data_shreds_used%32UL), first_batch_fec_cnt );
  if( FD_UNLIKELY( used_fec_cnt>fec_set_cnt || fec_set_cnt-used_fec_cnt<last_batch_fec_cnt+2UL ) ) return 0UL;

  ulong middle_batch_fec_cnt = fec_set_cnt - used_fec_cnt - last_batch_fec_cnt - 2UL;
  ulong min_batch            = wmark - max_microblock_sz;
  return ( middle_batch_fec_cnt / FD_SHRED_BATCH_FEC_SETS_WMARK ) * min_batch; /* W FEC per batch */
}

/* PEBBLE: fd_shred_batch_usage_t counts the bytes of the entries pack
   accounts in its data budget, as the shred tile batches them:
   closed_sz in the batches closed so far in the slot, pending_sz in
   the pending one.  Pack accounts the entries that carry transactions,
   for their whole size, header included.  It accounts neither the
   block markers nor the ticks, which the FEC sets
   fd_shred_batch_pack_data_max reserves cover.

   fd_shred_batch_usage_reset starts a slot.
   fd_shred_batch_usage_add counts the entry of entry_sz bytes at
   entry, which joins the pending batch.  is_marker is non-zero if it
   is a block marker instead of a fd_entry_batch_header_t followed by
   its transactions.  entry_sz may be 0 (no entry).
   fd_shred_batch_usage_close closes the pending batch. */
struct fd_shred_batch_usage {
  ulong closed_sz;
  ulong pending_sz;
};
typedef struct fd_shred_batch_usage fd_shred_batch_usage_t;

static inline void
fd_shred_batch_usage_reset( fd_shred_batch_usage_t * usage ) {
  usage->closed_sz  = 0UL;
  usage->pending_sz = 0UL;
}

static inline void
fd_shred_batch_usage_add( fd_shred_batch_usage_t * usage,
                          uchar const *            entry,
                          ulong                    entry_sz,
                          int                      is_marker ) {
  if( FD_UNLIKELY( is_marker || entry_sz<sizeof(fd_entry_batch_header_t) ) ) return;
  usage->pending_sz += fd_ulong_if( !!FD_LOAD( ulong, entry+offsetof(fd_entry_batch_header_t, txn_cnt) ), entry_sz, 0UL );
}

static inline void
fd_shred_batch_usage_close( fd_shred_batch_usage_t * usage ) {
  usage->closed_sz += usage->pending_sz;
  usage->pending_sz = 0UL;
}

#endif /* HEADER_fd_src_disco_shred_fd_shred_batch_h */
