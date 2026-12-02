#include "fd_pack_tile.c"

/* Tests the decisions taken by the pack tile when a Pebble auction
   stops or is canceled near the end of a slot, see the comment at the
   top of fd_pack_tile.c.  Only the paths that don't publish (no flush
   request) are exercised, so no stem is needed.  A local fseq stands
   for the one shred acknowledges flushes in. */

#define PACK_DEPTH (128UL)
#define EXECLE_CNT (4UL)

static uchar pack_scratch[ 1UL<<26 ] __attribute__((aligned(128)));

#define MS (1000L*1000L)

static uchar metrics_scratch[ FD_METRICS_FOOTPRINT( 0 ) ] __attribute__((aligned(FD_METRICS_ALIGN)));

static ulong flush_fseq_mem[ FD_FSEQ_FOOTPRINT/sizeof(ulong) ] __attribute__((aligned(FD_FSEQ_ALIGN)));

static fd_pack_ctx_t ctx[1];

/* The auction metrics, shared with the auction strategy */

static ulong
ended( ulong idx ) {
  return ctx->auction_ended[ idx ];
}

/* reset prepares ctx for an auction in slot, which starts at 0 and
   ends at 100 ms, and starts one. */

static void
reset( ulong slot,
       ulong max_cost ) {
  pebble_slot_reset( ctx );
  fd_pack_end_block( ctx->pack );
  ctx->leader_slot             = slot;
  ctx->slot_start_ns           = 0L;
  ctx->slot_end_ns             = 100L*MS;
  ctx->auction_delay_ns        = 5L*MS;
  ctx->auction_max_duration_ns = 4L*MS;
  ctx->limits.slot_max_cost    = max_cost;
  ctx->auction_end_cu          = 1UL;
  ctx->auction_deadline_ns     = 10L*MS;
  fd_pack_auction_begin( ctx->pack );
}

/* The flush, if any, is assumed acknowledged at once */

static void
test_is_last( void ) {
  /* Not the last slot of the window: a 1 ms margin */
  reset( 0UL, 1000UL );
  FD_TEST( !pebble_last_slot( ctx ) );
  FD_TEST( !pebble_is_last_round( ctx, 94L*MS ) ); /* 94+5+1 = 100 */
  FD_TEST(  pebble_is_last_round( ctx, 94L*MS+1L ) );

  /* Last slot of the window: no margin */
  reset( FD_EPOCH_SLOTS_PER_ROTATION-1UL, 1000UL );
  FD_TEST( pebble_last_slot( ctx ) );
  FD_TEST( !pebble_is_last_round( ctx, 95L*MS ) );
  FD_TEST(  pebble_is_last_round( ctx, 95L*MS+1L ) );
}

static void
test_stop( void ) {
  /* Not the last auction: it ends, and the next one is scheduled */
  reset( 0UL, 1000UL );
  ulong c = ended( FD_METRICS_ENUM_PACK_AUCTION_END_REASON_V_TARGET_CU_IDX );
  pebble_auction_end_condition( ctx, NULL, 50L*MS, PEBBLE_END_COND_TARGET_CU );
  FD_TEST( !fd_pack_auction_running( ctx->pack ) && !ctx->auction_last && !ctx->end_slot );
  FD_TEST( ctx->next_auction_ns==55L*MS );
  FD_TEST( ended( FD_METRICS_ENUM_PACK_AUCTION_END_REASON_V_TARGET_CU_IDX )==c+1UL );

  /* Last, on its target, block not full: continues with the full block
     as target.  Then its max duration ends the slot. */
  reset( 0UL, 1000UL );
  pebble_auction_end_condition( ctx, NULL, 95L*MS, PEBBLE_END_COND_TARGET_CU );
  FD_TEST( fd_pack_auction_running( ctx->pack ) && ctx->auction_last && !ctx->end_slot );
  FD_TEST( ctx->auction_end_cu==1000UL );
  c = ended( FD_METRICS_ENUM_PACK_AUCTION_END_REASON_V_MAX_DURATION_SLOT_END_IDX );
  pebble_auction_end_condition( ctx, NULL, 96L*MS, PEBBLE_END_COND_MAX_DURATION );
  FD_TEST( !fd_pack_auction_running( ctx->pack ) && ctx->end_slot && ctx->next_auction_ns==LONG_MAX );
  FD_TEST( ended( FD_METRICS_ENUM_PACK_AUCTION_END_REASON_V_MAX_DURATION_SLOT_END_IDX )==c+1UL );

  /* Last, on its target, block full: ends the slot */
  reset( 0UL, 0UL );
  c = ended( FD_METRICS_ENUM_PACK_AUCTION_END_REASON_V_TARGET_CU_SLOT_END_IDX );
  pebble_auction_end_condition( ctx, NULL, 95L*MS, PEBBLE_END_COND_TARGET_CU );
  FD_TEST( !fd_pack_auction_running( ctx->pack ) && ctx->end_slot );
  FD_TEST( ended( FD_METRICS_ENUM_PACK_AUCTION_END_REASON_V_TARGET_CU_SLOT_END_IDX )==c+1UL );

  /* Last, no more transactions: ends the slot */
  reset( 0UL, 1000UL );
  c = ended( FD_METRICS_ENUM_PACK_AUCTION_END_REASON_V_EXHAUSTED_SLOT_END_IDX );
  pebble_auction_end_condition( ctx, NULL, 95L*MS, PEBBLE_END_COND_EXHAUSTED );
  FD_TEST( !fd_pack_auction_running( ctx->pack ) && ctx->end_slot );
  FD_TEST( ended( FD_METRICS_ENUM_PACK_AUCTION_END_REASON_V_EXHAUSTED_SLOT_END_IDX )==c+1UL );

  /* Last slot of the window: the max duration doesn't end the auction
     nor the slot.  Running out of transactions ends the auction only:
     the rest of the block is pre-executed until the slot ends.  A full
     block ends both. */
  reset( FD_EPOCH_SLOTS_PER_ROTATION-1UL, 1000UL );
  pebble_auction_end_condition( ctx, NULL, 96L*MS, PEBBLE_END_COND_MAX_DURATION );
  FD_TEST( fd_pack_auction_running( ctx->pack ) && ctx->auction_last && !ctx->end_slot );
  FD_TEST( ctx->auction_deadline_ns==LONG_MAX );
  pebble_auction_end_condition( ctx, NULL, 97L*MS, PEBBLE_END_COND_TARGET_CU );
  FD_TEST( fd_pack_auction_running( ctx->pack ) && !ctx->end_slot ); /* block not full */
  c = ended( FD_METRICS_ENUM_PACK_AUCTION_END_REASON_V_EXHAUSTED_IDX );
  pebble_auction_end_condition( ctx, NULL, 98L*MS, PEBBLE_END_COND_EXHAUSTED );
  FD_TEST( !fd_pack_auction_running( ctx->pack ) && !ctx->end_slot && ctx->next_auction_ns==100L*MS );
  FD_TEST( ended( FD_METRICS_ENUM_PACK_AUCTION_END_REASON_V_EXHAUSTED_IDX )==c+1UL );
  FD_TEST( pebble_preexec_budget( ctx, 98L*MS )==1000UL );
  pebble_auction_poll( ctx, 100L*MS-1L );
  FD_TEST( !fd_pack_auction_running( ctx->pack ) && !ctx->end_slot );

  reset( FD_EPOCH_SLOTS_PER_ROTATION-1UL, 0UL );
  c = ended( FD_METRICS_ENUM_PACK_AUCTION_END_REASON_V_TARGET_CU_SLOT_END_IDX );
  pebble_auction_end_condition( ctx, NULL, 98L*MS, PEBBLE_END_COND_TARGET_CU );
  FD_TEST( !fd_pack_auction_running( ctx->pack ) && ctx->end_slot );
  FD_TEST( ended( FD_METRICS_ENUM_PACK_AUCTION_END_REASON_V_TARGET_CU_SLOT_END_IDX )==c+1UL );

  /* An auction ongoing when the slot ends is counted as SlotEnd, the
     reason shared with the auction strategy */
  reset( 0UL, 1000UL );
  c = ended( FD_METRICS_ENUM_PACK_AUCTION_END_REASON_V_SLOT_END_IDX );
  pebble_end_auction_at_slot_end( ctx );
  FD_TEST( ended( FD_METRICS_ENUM_PACK_AUCTION_END_REASON_V_SLOT_END_IDX )==c+1UL );
  fd_pack_end_block( ctx->pack );
  FD_TEST( !fd_pack_auction_running( ctx->pack ) );

  /* In the last slot of the window, a time that is the last auction
     with the margin is not without it */
  reset( FD_EPOCH_SLOTS_PER_ROTATION-1UL, 1000UL );
  pebble_auction_end_condition( ctx, NULL, 94L*MS+MS/2L, PEBBLE_END_COND_MAX_DURATION );
  FD_TEST( !fd_pack_auction_running( ctx->pack ) && !ctx->auction_last && !ctx->end_slot );
}

static void
test_cancel( void ) {
  /* The block already consumed the target (0 here): canceled and
     rescheduled, unless it is the last auction, in which case a full
     block ends the slot */
  reset( 0UL, 0UL );
  fd_pack_auction_end( ctx->pack );
  ctx->next_auction_ns = 50L*MS;
  ulong c = ctx->auction_cancelled;
  pebble_auction_poll( ctx, 50L*MS );
  FD_TEST( !fd_pack_auction_running( ctx->pack ) && !ctx->end_slot && ctx->next_auction_ns==55L*MS );
  FD_TEST( ctx->auction_cancelled==c+1UL );

  ctx->next_auction_ns = 96L*MS;
  pebble_auction_poll( ctx, 96L*MS );
  FD_TEST( !fd_pack_auction_running( ctx->pack ) && ctx->end_slot && ctx->next_auction_ns==LONG_MAX );
  FD_TEST( ctx->auction_cancelled==c+2UL );
  FD_TEST( prevent_park( ctx ) );

  /* Not canceled: starts with the linear target, 1000 CUs at 94 ms
     (see test_target) */
  reset( 0UL, 1000UL );
  fd_pack_auction_end( ctx->pack );
  ctx->next_auction_ns = 45L*MS;
  pebble_auction_poll( ctx, 45L*MS );
  FD_TEST( fd_pack_auction_running( ctx->pack ) && !ctx->auction_last );
  FD_TEST( ctx->auction_end_cu==531UL && ctx->auction_deadline_ns==49L*MS ); /* 1000*50/94 */
}

/* The CU target is proportional to the time elapsed in the slot, and
   reaches the full block at the earliest time the slot can end: except
   in the last slot of the window, auction_delay_ns plus
   LAST_AUCTION_MARGIN_NS (6 ms here) before its end, when a round
   ending is the last (see test_is_last). */

static void
test_target( void ) {
  reset( 0UL, 94000UL );
  FD_TEST( pebble_target( ctx, -1L*MS       )==0UL     );
  FD_TEST( pebble_target( ctx, 47L*MS       )==47000UL );
  FD_TEST( pebble_target( ctx, 94L*MS-1000L )==93999UL );
  FD_TEST( pebble_target( ctx, 94L*MS       )==94000UL );
  FD_TEST( pebble_target( ctx, 100L*MS      )==94000UL );
  FD_TEST( !pebble_is_last_round( ctx, 94L*MS ) && pebble_is_last_round( ctx, 94L*MS+1L ) );

  /* Last slot of the window: it only ends early once the block is
     full */
  reset( FD_EPOCH_SLOTS_PER_ROTATION-1UL, 100000UL );
  FD_TEST( pebble_target( ctx, 47L*MS       )==47000UL  );
  FD_TEST( pebble_target( ctx, 94L*MS       )==94000UL  );
  FD_TEST( pebble_target( ctx, 100L*MS      )==100000UL );

  /* A slot shorter than the margin: the full block at once */
  reset( 0UL, 1000UL );
  ctx->slot_end_ns = 5L*MS;
  FD_TEST( pebble_target( ctx, 0L )==0UL    );
  FD_TEST( pebble_target( ctx, 1L )==1000UL );
  fd_pack_auction_end( ctx->pack );
}

/* An auction is exhausted once the last scan found nothing to
   schedule and no microblock is in flight, pre-executed ones included:
   their completion may make a skipped transaction schedulable. */

static void
test_exhausted( void ) {
  reset( 0UL, 1000UL );
  static fd_txn_e_t out[ MAX_TXN_PER_MICROBLOCK ];
  FD_TEST( !fd_pack_schedule_next_microblock( ctx->pack, CUS_PER_MICROBLOCK, 0UL, FD_PACK_SCHEDULE_TXN, out ) );
  FD_TEST( fd_pack_pebble_sched_status( ctx->pack )==FD_PACK_PEBBLE_SCHED_STATUS_EXHAUSTED );
  FD_TEST( pebble_auction_exhausted( ctx ) );

  /* A microblock in flight on execle 2, auctioned or not */
  ctx->execle_idle_bitset &= ~(1UL<<2);
  FD_TEST( !pebble_auction_exhausted( ctx ) );
  ctx->execle_idle_bitset |= 1UL<<2;

  /* No auctioned transaction was looked at */
  FD_TEST( !fd_pack_schedule_next_microblock( ctx->pack, CUS_PER_MICROBLOCK, 0UL, 0, out ) );
  FD_TEST( !pebble_auction_exhausted( ctx ) );

  fd_pack_auction_end( ctx->pack );
  FD_TEST( !pebble_auction_exhausted( ctx ) );
}

/* PEBBLE preexec: how long a pre-execution takes is learned from the
   pre-executed microblocks: the ones that executed something update
   the time per CU, the others the floor. */

static int
near( double x,
      double y ) {
  return x-y<1e-6 && y-x<1e-6;
}

static void
test_preexec_learn( void ) {
  pebble_preexec_model_init( ctx );
  FD_TEST( pebble_preexec_ns_per_cu( ctx )==5. && ctx->preexec_floor_ns==50000. );

  /* A sample moves an average by 1/64 of its difference */
  pebble_preexec_learn( ctx, 30000UL, 0UL );
  FD_TEST( ctx->preexec_floor_ns==50000.-20000./64. );
  FD_TEST( pebble_preexec_ns_per_cu( ctx )==5. );
  pebble_preexec_learn( ctx, 1500000UL, 200000UL );
  FD_TEST( ctx->preexec_ema_ns ==500000.+1000000./64. );
  FD_TEST( ctx->preexec_ema_cus==100000.+ 100000./64. );
  FD_TEST( ctx->preexec_floor_ns==50000.-20000./64. );

  /* Converges */
  for( ulong i=0UL; i<2000UL; i++ ) pebble_preexec_learn( ctx, 1000000UL, 100000UL );
  FD_TEST( near( pebble_preexec_ns_per_cu( ctx ), 10. ) );
  for( ulong i=0UL; i<2000UL; i++ ) pebble_preexec_learn( ctx, 40000UL, 0UL );
  FD_TEST( near( ctx->preexec_floor_ns, 40000. ) );

  /* A sample counts for 10 ms at most */
  double ema_ns = ctx->preexec_ema_ns;
  pebble_preexec_learn( ctx, ULONG_MAX, 100000UL );
  FD_TEST( ctx->preexec_ema_ns==ema_ns+(1e7-ema_ns)/64. );
  double floor_ns = ctx->preexec_floor_ns;
  pebble_preexec_learn( ctx, 1UL<<40, 0UL );
  FD_TEST( ctx->preexec_floor_ns==floor_ns+(1e7-floor_ns)/64. );

  pebble_preexec_model_init( ctx );
}

/* PEBBLE preexec: pending transactions are pre-executed between
   auctions, until the start of the next one, as long as the CUs
   consumed, counting the estimates of the microblocks in flight, stay
   within the target it would have at its start without its lookahead
   (1 CU/us here: 94000 CUs over the 94 ms from the start of the slot to
   its earliest end, see test_target), and only the transactions
   expected to be done by that start (50 us plus 5 ns per CU at first):
   the budget is the smaller of the CUs left and of that time cap. */

static void
consume( ulong cus ) {
  fd_pack_rebate_t rebate[1] = {0};
  rebate->total_consumed = (uint)cus;
  fd_pack_rebate_cus( ctx->pack, rebate );
}

static void
test_preexec_budget( void ) {
  /* Next auction at 50 ms */
  reset( 0UL, 94000UL );
  fd_pack_auction_end( ctx->pack );
  pebble_schedule_round( ctx, 50L*MS );
  FD_TEST( pebble_preexec_budget( ctx, 10L*MS    )==50000UL );
  FD_TEST( pebble_preexec_budget( ctx, 50L*MS-1L )==0UL     ); /* no time left */
  FD_TEST( pebble_preexec_budget( ctx, 50L*MS    )==0UL     );

  /* The time cap */
  FD_TEST( pebble_preexec_time_cap( ctx, 50L*MS, 50L*MS-50000L  )==0UL      );
  FD_TEST( pebble_preexec_time_cap( ctx, 50L*MS, 50L*MS-50005L  )==1UL      );
  FD_TEST( pebble_preexec_time_cap( ctx, 50L*MS, 50L*MS-100000L )==10000UL  );
  FD_TEST( pebble_preexec_time_cap( ctx, 50L*MS, 50L*MS+1L      )==0UL      );
  FD_TEST( pebble_preexec_time_cap( ctx, LONG_MAX, 0L           )==ULONG_MAX );
  FD_TEST( pebble_preexec_budget( ctx, 50L*MS-100000L )==10000UL  );
  FD_TEST( pebble_preexec_budget( ctx, 50L*MS-300000L )==50000UL  ); /* both */
  FD_TEST( pebble_preexec_budget( ctx, 50L*MS-300005L )==50000UL  ); /* the CUs left */
  FD_TEST( pebble_preexec_budget( ctx, 50L*MS-299995L )==49999UL  ); /* the time cap */
  /* Learned: 10 ns per CU after 40 us */
  ctx->preexec_ema_ns   = 1e6;
  ctx->preexec_ema_cus  = 1e5;
  ctx->preexec_floor_ns = 4e4;
  FD_TEST( pebble_preexec_budget( ctx, 50L*MS-140000L )==10000UL );
  FD_TEST( pebble_preexec_budget( ctx, 50L*MS-40000L  )==0UL     );
  pebble_preexec_model_init( ctx );

  consume( 49999UL );
  FD_TEST( pebble_preexec_budget( ctx, 10L*MS )==1UL );
  consume( 1UL );
  FD_TEST( pebble_preexec_budget( ctx, 10L*MS )==0UL );

  /* Waiting for a flush: the ack assumed to come now, the start 5 ms
     later */
  reset( 0UL, 94000UL );
  fd_pack_auction_end( ctx->pack );
  ctx->next_auction_ns = LONG_MAX;
  ctx->flush_round_id  = 1U;
  consume( 24999UL );
  FD_TEST( pebble_preexec_budget( ctx, 20L*MS )==1UL );
  consume( 1UL );
  FD_TEST( pebble_preexec_budget( ctx, 20L*MS )==0UL );
  FD_TEST( pebble_preexec_budget( ctx, 20L*MS+MS/100L )==10UL ); /* 10 more CUs */
  /* Done within the 5 ms to the start: 4950 CUs at 1 us per CU */
  ctx->preexec_ema_ns   = 1e8;
  ctx->preexec_ema_cus  = 1e5;
  FD_TEST( pebble_preexec_budget( ctx, 20L*MS+MS )==1000UL );
  FD_TEST( pebble_preexec_budget( ctx, 30L*MS    )==4950UL );
  pebble_preexec_model_init( ctx );

  /* No next auction in this slot */
  ctx->flush_round_id = 0U;
  FD_TEST( pebble_preexec_budget( ctx, 20L*MS )==0UL );

  /* A next auction after the earliest end of the slot: the full
     block */
  reset( 0UL, 94000UL );
  fd_pack_auction_end( ctx->pack );
  pebble_schedule_round( ctx, 96L*MS );
  consume( 93999UL );
  FD_TEST( pebble_preexec_budget( ctx, 90L*MS )==1UL );
  consume( 1UL );
  FD_TEST( pebble_preexec_budget( ctx, 90L*MS )==0UL );
  pebble_schedule_round( ctx, 120L*MS );
  FD_TEST( pebble_preexec_budget( ctx, 90L*MS )==0UL );

  /* Last slot of the window: until its end */
  reset( FD_EPOCH_SLOTS_PER_ROTATION-1UL, 100000UL );
  fd_pack_auction_end( ctx->pack );
  pebble_schedule_round( ctx, 96L*MS );
  FD_TEST( pebble_preexec_budget( ctx, 90L*MS )==96000UL );
  pebble_schedule_round( ctx, 120L*MS );
  FD_TEST( pebble_preexec_budget( ctx, 90L*MS )==100000UL );
  fd_pack_end_block( ctx->pack );
}

/* While waiting for shred to acknowledge a flush, the ack is assumed to
   come now: except in the last slot of the window, the slot ends once
   the next auction could not last 1 ms even so.  wait_flush ends the
   auction started by reset, which flushed its last microblock, and
   returns its round id. */

static uint
wait_flush( void ) {
  fd_pack_auction_end( ctx->pack );
  ctx->round_cnt           = 1U;
  ctx->flush_round_id      = fd_pack_pebble_round_id( ctx->pack );
  ctx->flush_wait_start_ns = 90L*MS;
  ctx->next_auction_ns     = LONG_MAX;
  return ctx->flush_round_id;
}

static void
test_flush_ack( void ) {
  long now = 1796166618826249499L; /* a recent wallclock */
  ulong ack = fd_pack_flush_ack( 0x7FFFFFFFU, now-3000000L );
  FD_TEST( fd_pack_flush_ack_round_id( ack )==0x7FFFFFFFU );
  FD_TEST( fd_pack_flush_ack_ns( ack, now )==now-3000000L );
  ack = fd_pack_flush_ack( 1U, now );
  FD_TEST( fd_pack_flush_ack_round_id( ack )==1U );
  FD_TEST( fd_pack_flush_ack_ns( ack, now          )==now          );
  FD_TEST( fd_pack_flush_ack_ns( ack, now+(1L<<32)-1L )==now );
  FD_TEST( fd_pack_flush_ack_ns( ack, now+(1L<<32) )==now+(1L<<32) ); /* too old: read as sent now */
  /* Sent slightly after now (the clocks of the tiles differ): now */
  FD_TEST( fd_pack_flush_ack_ns( fd_pack_flush_ack( 1U, now+1000L ), now )==now );
}

static void
test_flush_wait( void ) {
  /* Acknowledged in time for an auction of 1 ms: it starts 5 ms after
     shred sent the flush */
  reset( 0UL, 1000UL );
  uint round_id = wait_flush();
  fd_fseq_update( ctx->flush_fseq, fd_pack_flush_ack( round_id-1U, 93L*MS ) ); /* an earlier flush */
  pebble_auction_poll( ctx, 94L*MS );
  FD_TEST( ctx->flush_round_id==round_id && !ctx->end_slot && ctx->next_auction_ns==LONG_MAX );
  FD_TEST( pebble_preexec_budget( ctx, 94L*MS )==1000UL ); /* start assumed at 99 ms, after the earliest end */
  fd_fseq_update( ctx->flush_fseq, fd_pack_flush_ack( round_id, 94L*MS ) );
  pebble_auction_poll( ctx, 94L*MS );
  FD_TEST( !ctx->flush_round_id && !ctx->end_slot && ctx->next_auction_ns==99L*MS );

  /* Seen 2 ms after it was sent: the start is still 5 ms after it */
  reset( 0UL, 1000UL );
  round_id = wait_flush();
  fd_fseq_update( ctx->flush_fseq, fd_pack_flush_ack( round_id, 92L*MS ) );
  pebble_auction_poll( ctx, 94L*MS );
  FD_TEST( !ctx->flush_round_id && !ctx->end_slot && ctx->next_auction_ns==97L*MS );

  /* Seen more than 5 ms after it was sent: the round starts now */
  reset( 0UL, 1000UL );
  round_id = wait_flush();
  fd_fseq_update( ctx->flush_fseq, fd_pack_flush_ack( round_id, 85L*MS ) );
  pebble_auction_poll( ctx, 94L*MS );
  FD_TEST( !ctx->flush_round_id && !ctx->end_slot && ctx->next_auction_ns==94L*MS );
  FD_TEST( fd_pack_auction_running( ctx->pack ) );
  fd_pack_auction_end( ctx->pack );

  /* Sent slightly after now, as the clocks differ: sent now */
  reset( 0UL, 1000UL );
  round_id = wait_flush();
  fd_fseq_update( ctx->flush_fseq, fd_pack_flush_ack( round_id, 94L*MS+1000L ) );
  pebble_auction_poll( ctx, 94L*MS );
  FD_TEST( !ctx->flush_round_id && !ctx->end_slot && ctx->next_auction_ns==99L*MS );

  /* Not acknowledged in time, or too late: the slot ends */
  reset( 0UL, 1000UL );
  wait_flush();
  pebble_auction_poll( ctx, 94L*MS+1L );
  FD_TEST( ctx->end_slot && ctx->next_auction_ns==LONG_MAX );

  reset( 0UL, 1000UL );
  round_id = wait_flush();
  fd_fseq_update( ctx->flush_fseq, fd_pack_flush_ack( round_id, 94L*MS+1L ) );
  pebble_auction_poll( ctx, 94L*MS+1L );
  FD_TEST( ctx->end_slot && ctx->next_auction_ns==LONG_MAX );

  /* Seen too late for an auction of 1 ms, but sent in time: it starts
     5 ms after it was sent */
  reset( 0UL, 1000UL );
  round_id = wait_flush();
  fd_fseq_update( ctx->flush_fseq, fd_pack_flush_ack( round_id, 93L*MS ) );
  pebble_auction_poll( ctx, 94L*MS+1L );
  FD_TEST( !ctx->flush_round_id && !ctx->end_slot && ctx->next_auction_ns==98L*MS );

  /* Round ids wrap from 2^31-1 to 1: the ack of the round before the
     wrap is not the one of the round after it */
  FD_TEST(  fd_pack_round_before( 0x7FFFFFFEU, 0x7FFFFFFFU ) );
  FD_TEST(  fd_pack_round_before( 0x7FFFFFFFU, 1U          ) );
  FD_TEST( !fd_pack_round_before( 1U,          0x7FFFFFFFU ) );
  FD_TEST( !fd_pack_round_before( 1U,          1U          ) );
  reset( 0UL, 1000UL );
  wait_flush();
  ctx->flush_round_id = 1U;
  fd_fseq_update( ctx->flush_fseq, fd_pack_flush_ack( 0x7FFFFFFFU, 50L*MS ) );
  pebble_auction_poll( ctx, 50L*MS );
  FD_TEST( ctx->flush_round_id==1U && ctx->next_auction_ns==LONG_MAX );
  fd_fseq_update( ctx->flush_fseq, fd_pack_flush_ack( 1U, 50L*MS ) );
  pebble_auction_poll( ctx, 50L*MS );
  FD_TEST( !ctx->flush_round_id && ctx->next_auction_ns==55L*MS );

  /* Last slot of the window: the slot does not end, and once no
     auction can start before its end, the rest of the block is
     pre-executed */
  reset( FD_EPOCH_SLOTS_PER_ROTATION-1UL, 1000UL );
  round_id = wait_flush();
  pebble_auction_poll( ctx, 96L*MS );
  FD_TEST( ctx->flush_round_id==round_id && !ctx->end_slot );
  FD_TEST( pebble_preexec_budget( ctx, 96L*MS )==1000UL );
  fd_fseq_update( ctx->flush_fseq, fd_pack_flush_ack( round_id, 96L*MS ) );
  pebble_auction_poll( ctx, 96L*MS );
  FD_TEST( !ctx->flush_round_id && !ctx->end_slot && ctx->next_auction_ns==101L*MS );
  pebble_auction_poll( ctx, 99L*MS );
  FD_TEST( !fd_pack_auction_running( ctx->pack ) );
  FD_TEST( pebble_preexec_budget( ctx, 99L*MS )==1000UL );
  fd_pack_end_block( ctx->pack );
}

/* While leader, pack reads for no longer than the last scan took, at
   least one frag, and leaves the transactions on resolv_pack while a
   round is ongoing. */

static void
test_before_frag( void ) {
  ctx->in_kind[ 0 ] = (int)IN_KIND_RESOLV;
  ctx->in_kind[ 1 ] = (int)IN_KIND_REPLAY;

  /* Not leader: everything is read */
  reset( 0UL, 1000UL );
  ctx->leader_slot     = ULONG_MAX;
  ctx->last_scan_ticks = 0L;
  ctx->read_start      = 1L;
  FD_TEST( !before_frag( ctx, 0UL, 0UL, 0UL ) && !before_frag( ctx, 1UL, 0UL, 0UL ) );

  /* A round is ongoing: not resolv_pack */
  reset( 0UL, 1000UL );
  FD_TEST( fd_pack_auction_running( ctx->pack ) );
  ctx->last_scan_ticks = LONG_MAX;
  FD_TEST( before_frag( ctx, 0UL, 0UL, 0UL )==-1 );
  FD_TEST( ctx->read_start==LONG_MAX ); /* opens no read window */
  FD_TEST( !before_frag( ctx, 1UL, 0UL, 0UL ) );

  /* Between rounds, the last scan took no time: one frag, then a scan */
  fd_pack_auction_end( ctx->pack );
  ctx->last_scan_ticks = 0L;
  ctx->read_start      = LONG_MAX;
  ctx->skip_cnt        = 1L;
  FD_TEST( !before_frag( ctx, 0UL, 0UL, 0UL ) && ctx->read_start!=LONG_MAX );
  FD_TEST( before_frag( ctx, 0UL, 0UL, 0UL )==-1 && ctx->skip_cnt==0L );
  FD_TEST( before_frag( ctx, 1UL, 0UL, 0UL )==-1 );

  /* Within the time the last scan took */
  ctx->last_scan_ticks = LONG_MAX;
  ctx->read_start      = LONG_MAX;
  for( ulong i=0UL; i<10UL; i++ ) FD_TEST( !before_frag( ctx, i&1UL, 0UL, 0UL ) );
  fd_pack_end_block( ctx->pack );
}

/* stem_model runs iter_cnt iterations of the stem loop of pack over
   polled_in_cnt links polled round robin, link 0 being resolv_pack
   with *resolv_cnt frags waiting, the others empty: after_credit
   (pebble_skip_scan, then a scan that schedules something, after which
   after_credit lets stem poll each link once), then a poll (before_frag
   and pebble_frag_read).  Returns the scan count, and in reads[ s ] the
   frags read after scan s, for s<scan count. */

static ulong
stem_model( ulong   iter_cnt,
            ulong * resolv_cnt,
            ulong * reads ) {
  ulong scan_cnt = 0UL;
  ulong in_seq   = 0UL;
  for( ulong it=0UL; it<iter_cnt; it++ ) {
    if( !pebble_skip_scan( ctx ) ) {
      reads[ scan_cnt++ ] = 0UL;
      ctx->skip_cnt = fd_long_max( ctx->skip_cnt, ctx->polled_in_cnt-1L );
    }
    if( !in_seq && *resolv_cnt && !before_frag( ctx, 0UL, 0UL, 0UL ) ) {
      (*resolv_cnt)--;
      if( scan_cnt ) reads[ scan_cnt-1UL ]++;
      pebble_frag_read( ctx );
    }
    in_seq = (in_seq+1UL) % (ulong)ctx->polled_in_cnt;
  }
  return scan_cnt;
}

/* After a scan, pack reads every frag waiting on resolv_pack within the
   time the scan took, polling the other links in between, before it
   scans again.  With no time, it reads one frag per scan. */

static void
test_read_window( void ) {
  ctx->in_kind[ 0 ] = (int)IN_KIND_RESOLV;
  for( ulong n=2UL; n<=4UL; n++ ) {
    reset( 0UL, 1000UL );
    fd_pack_auction_end( ctx->pack );
    ctx->polled_in_cnt   = (long)n;
    ctx->skip_cnt        = 0L;
    ctx->read_start      = LONG_MAX;
    ctx->last_scan_ticks = LONG_MAX;
    ulong resolv_cnt = 20UL;
    ulong reads[ 64 ];
    ulong scan_cnt = stem_model( 25UL*n, &resolv_cnt, reads );
    FD_TEST( !resolv_cnt && scan_cnt>=2UL && reads[ 0 ]==20UL );
    for( ulong s=1UL; s<scan_cnt; s++ ) FD_TEST( !reads[ s ] );

    ctx->skip_cnt        = 0L;
    ctx->read_start      = LONG_MAX;
    ctx->last_scan_ticks = 0L;
    resolv_cnt = 5UL;
    scan_cnt = stem_model( 12UL*n, &resolv_cnt, reads );
    FD_TEST( !resolv_cnt && scan_cnt>=5UL );
    for( ulong s=0UL; s<5UL; s++ ) FD_TEST( reads[ s ]==1UL );
    fd_pack_end_block( ctx->pack );
  }
  ctx->polled_in_cnt = 0L;
}

/* pack reads for no longer than the last scan took, nor past what
   after_credit has to do: the start of the next round, the deadline of
   the ongoing one, or the flush ack it waits for. */

static void
test_read_more( void ) {
  reset( 0UL, 1000UL );
  fd_pack_auction_end( ctx->pack );
  ctx->read_start      = 1000L;
  ctx->last_scan_ticks = 500L;
  FD_TEST(  pebble_read_more( ctx, 1499L, 10L*MS ) );
  FD_TEST( !pebble_read_more( ctx, 1500L, 10L*MS ) );

  /* The next round is due */
  pebble_schedule_round( ctx, 20L*MS );
  FD_TEST(  pebble_read_more( ctx, 1200L, 20L*MS-1L ) );
  FD_TEST( !pebble_read_more( ctx, 1200L, 20L*MS    ) );

  /* The deadline of the ongoing round is due */
  fd_pack_auction_begin( ctx->pack );
  ctx->auction_deadline_ns = 22L*MS;
  FD_TEST(  pebble_read_more( ctx, 1200L, 22L*MS-1L ) );
  FD_TEST( !pebble_read_more( ctx, 1200L, 22L*MS    ) );

  /* The flush ack arrived */
  uint round_id = wait_flush();
  FD_TEST(  pebble_read_more( ctx, 1200L, 23L*MS ) );
  fd_fseq_update( ctx->flush_fseq, fd_pack_flush_ack( round_id-1U, 23L*MS ) ); /* an earlier flush */
  FD_TEST(  pebble_read_more( ctx, 1200L, 23L*MS ) );
  fd_fseq_update( ctx->flush_fseq, fd_pack_flush_ack( round_id, 23L*MS ) );
  FD_TEST( !pebble_read_more( ctx, 1200L, 23L*MS ) );
  fd_pack_end_block( ctx->pack );
}

/* An auction starts once every execle is idle, after its scheduled
   start, with its target and deadline from then.  Nothing is
   pre-executed while it waits. */

static void
test_start_wait_idle( void ) {
  reset( 0UL, 1000UL );
  fd_pack_auction_end( ctx->pack );
  pebble_schedule_round( ctx, 45L*MS );

  /* A microblock in flight on execle 1 */
  ctx->execle_idle_bitset &= ~(1UL<<1);
  pebble_auction_poll( ctx, 45L*MS );
  FD_TEST( !fd_pack_auction_running( ctx->pack ) );
  FD_TEST( !pebble_preexec_budget( ctx, 45L*MS ) );

  /* It completed: the auction starts */
  ctx->execle_idle_bitset |= 1UL<<1;
  pebble_auction_poll( ctx, 46L*MS );
  FD_TEST( fd_pack_auction_running( ctx->pack ) );
  FD_TEST( ctx->auction_end_cu==542UL && ctx->auction_deadline_ns==50L*MS ); /* 1000*51/94 */
  fd_pack_auction_end( ctx->pack );
}

int
main( int     argc,
      char ** argv ) {
  fd_boot( &argc, &argv );
  fd_metrics_register( (ulong *)fd_metrics_new( metrics_scratch, 0UL ) );

  fd_rng_t _rng[1]; fd_rng_t * rng = fd_rng_join( fd_rng_new( _rng, 0U, 0UL ) );
  fd_pack_limits_t limits[1] = {{
    .max_cost_per_block           = FD_PACK_MAX_COST_PER_BLOCK_UPPER_BOUND,
    .max_write_cost_per_acct      = FD_PACK_MAX_WRITE_COST_PER_ACCT_UPPER_BOUND,
    .max_data_bytes_per_block     = 1024UL*1024UL,
    .max_txn_per_microblock       = 1UL,
    .max_microblocks_per_block    = 1024UL,
    .max_allocated_data_per_block = FD_PACK_MAX_ALLOCATED_DATA_PER_BLOCK,
  }};
  FD_TEST( fd_pack_footprint( PACK_DEPTH, 1UL, EXECLE_CNT, limits )<=sizeof(pack_scratch) );
  ctx->pack     = fd_pack_join( fd_pack_new( pack_scratch, PACK_DEPTH, 1UL, EXECLE_CNT, limits, NULL, 0UL, rng ) );
  ctx->strategy = FD_PACK_STRATEGY_PEBBLE;
  fd_pack_set_pebble( ctx->pack, 1 );
  ctx->execle_cnt         = EXECLE_CNT;
  ctx->execle_idle_bitset = fd_ulong_mask_lsb( (int)EXECLE_CNT );
  ctx->flush_fseq         = fd_fseq_join( fd_fseq_new( flush_fseq_mem, ULONG_MAX ) );
  FD_TEST( ctx->flush_fseq );
  FD_TEST( fd_histf_join( fd_metrics_histf_new_ns( ctx->auction_duration, FD_MHIST_EDGES_NS( PACK, AUCTION_DURATION_NANOS ) ) ) );
  pebble_preexec_model_init( ctx );

  test_is_last();
  test_stop();
  test_cancel();
  test_target();
  test_exhausted();
  test_preexec_learn();
  test_preexec_budget();
  test_flush_ack();
  test_flush_wait();
  test_before_frag();
  test_read_more();
  test_read_window();
  test_start_wait_idle();

  fd_fseq_delete( fd_fseq_leave( ctx->flush_fseq ) );
  fd_pack_delete( fd_pack_leave( ctx->pack ) );
  fd_rng_delete( fd_rng_leave( rng ) );
  FD_LOG_NOTICE(( "pass" ));
  fd_halt();
  return 0;
}
