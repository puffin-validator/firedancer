#include "fd_shred_batch.h"
#include "../../flamenco/runtime/fd_slot_params.h"
#include "../../util/fd_util.h"

int
main( int     argc,
      char ** argv ) {
  fd_boot( &argc, &argv );

  /* One-txn microblocks (SMALL_MICROBLOCKS): largest shred-tile entry
     is header + FD_TPU_MTU. */
  ulong const M = sizeof(fd_entry_batch_header_t) + FD_TPU_MTU;
  FD_TEST( M==4144UL );

  /* Helper must fail closed on impossible inputs. */
  FD_TEST( !fd_shred_batch_pack_data_max( 0UL, M ) );
  FD_TEST( !fd_shred_batch_pack_data_max( 96UL, M ) ); /* 3 FEC, less than first+last reserve */
  FD_TEST( !fd_shred_batch_pack_data_max( 128UL, 30000UL ) ); /* PEBBLE: 4 FEC, less than 1+2+2 */
  FD_TEST( !fd_shred_batch_pack_data_max( 24576UL, FD_SHRED_BATCH_WMARK_CHAINED ) );

  /* Smallest local block size that still lets pack schedule entries.
     PEBBLE: the pack tile keeps one FEC set of payload out of the
     budget for the padding of flushes, so the budget must exceed it. */
  FD_TEST( fd_shred_batch_pack_data_max( FD_SHRED_BATCH_PACK_MIN_SHREDS-1UL, M )<=FD_SHREDDER_CHAINED_FEC_SET_PAYLOAD_SZ   );
  FD_TEST( fd_shred_batch_pack_data_max( FD_SHRED_BATCH_PACK_MIN_SHREDS,     M )>=FD_SHREDDER_CHAINED_FEC_SET_PAYLOAD_SZ+M );

  /* Helper is nonzero at every slot-time shred count.  Fewer shreds
     must yield a strictly smaller byte budget.  shred_safe is below
     the no-padding payload (every data shred full). */
  fd_slot_params_t const stages[] = {
    FD_SLOT_PARAMS_400MS,
    FD_SLOT_PARAMS_350MS,
    FD_SLOT_PARAMS_300MS,
    FD_SLOT_PARAMS_250MS,
    FD_SLOT_PARAMS_200MS,
  };
  ulong prev = ULONG_MAX;
  for( ulong i=0UL; i<sizeof(stages)/sizeof(stages[0]); i++ ) {
    ulong shreds                        = stages[i].max_shred_idx;
    ulong max_stage_data_shred_capacity = ( shreds / 32UL ) * FD_SHREDDER_CHAINED_FEC_SET_PAYLOAD_SZ;
    ulong shred_safe                    = fd_shred_batch_pack_data_max( shreds, M );
    FD_TEST( shred_safe );
    FD_TEST( shred_safe<prev );
    FD_TEST( shred_safe<max_stage_data_shred_capacity );
    prev = shred_safe;
  }

  /* Large microblocks pad more, so the same shred count yields
     fewer entry bytes.  PEBBLE: the last batch needs 2 FEC sets. */
  ulong const M_large                       = 30000UL;
  ulong const shreds_300                    = FD_SLOT_PARAMS_300MS.max_shred_idx;
  ulong const max_stage_data_shred_capacity = ( shreds_300 / 32UL ) * FD_SHREDDER_CHAINED_FEC_SET_PAYLOAD_SZ;
  ulong       shred_large                   = fd_shred_batch_pack_data_max( shreds_300, M_large );
  FD_TEST( shred_large );
  FD_TEST( shred_large<fd_shred_batch_pack_data_max( shreds_300, M ) );
  FD_TEST( shred_large<max_stage_data_shred_capacity );

  /* PEBBLE: with a watermark of 1 FEC set, the first batch uses 1 FEC
     set, the last one 2, 2 more are reserved, and each middle FEC set
     holds at least FD_SHRED_BATCH_WMARK_CHAINED-M entry bytes. */
  FD_TEST( FD_SHRED_BATCH_FEC_SETS_WMARK==1UL );
  ulong const min_batch = FD_SHRED_BATCH_WMARK_CHAINED-M;
  FD_TEST( !fd_shred_batch_pack_data_max( 128UL, M ) ); /* 4 FEC, less than 1+2+2 */
  FD_TEST( !fd_shred_batch_pack_data_max( 160UL, M ) ); /* 5 FEC, no middle FEC set left */
  FD_TEST( fd_shred_batch_pack_data_max( 192UL, M )==1UL*min_batch );
  FD_TEST( fd_shred_batch_pack_data_max( 224UL, M )==2UL*min_batch );

  FD_LOG_NOTICE(( "pass" ));
  fd_halt();
  return 0;
}
