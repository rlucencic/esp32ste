/*
 * The TT's second MC68901, the TT-MFP at $FFFA81-$FFFAAF (odd bytes), for
 * ST_TT builds only: mfp.c compiled again with its functions renamed, its
 * state its own (mfp.c decodes a register by the address's low six bits:
 * the same at $FFFA81). Its interrupts share level 6 with the ST's MFP
 * (st.c); TOS 3.06 polls its timers while it starts. Its GPIP inputs idle
 * high, nothing on its timers' inputs; its USART is the TT's Serial 1 (a
 * three-wire line: no handshake inputs).
 */
#ifdef ST_TT
#define mfp_irq             ttmfp_irq
#define mfp_ack             ttmfp_ack
#define mfp_set_gpip        ttmfp_set_gpip
#define mfp_reset           ttmfp_reset
#define mfp_timer_event     ttmfp_timer_event
#define mfp_sync            ttmfp_sync
#define mfp_next_event      ttmfp_next_event
#define mfp_read            ttmfp_read
#define mfp_write           ttmfp_write
#define st_get_mfp_status   ttmfp_get_status
#define mfp_usart_hook      ttmfp_usart_hook
#define mfp_usart_receive   ttmfp_usart_receive
#include "mfp.c"
#else
typedef int tt_mfp_unused;                  /* (not a TT build: nothing here) */
#endif
