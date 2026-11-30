#ifndef COVER_RF_BRIDGE_H
#define COVER_RF_BRIDGE_H
#include "cover_radio.h"
#include "rf_proto.h"

/* Reserved only in the pinned recovery base, never assume other HarmonyNG
 * versions have left 0x33 unused. This envelope must not be sent to legacy
 * partners until the capability handshake succeeds on the paired slot. */
enum { CA_RF_TYPE=0x33, CA_RF_REPLY=6, CA_RF_VERSION=8, CA_RF_REQUEST=7 };
/* Send only after a current, explicit capability advertisement by the
 * paired Hub and when the Spotify artwork view is visible. */
int ca_pack_request_rf(rf_frame_t*,uint8_t slot,uint8_t seq,uint16_t id,uint64_t key);
int ca_unpack_request_rf(const rf_frame_t*,uint8_t bound_slot,uint16_t*,uint64_t*);
int ca_pack_rf(rf_frame_t*,uint8_t slot,uint8_t seq,const ca_frame*);
int ca_unpack_rf(const rf_frame_t*,uint8_t bound_slot,const ca_receiver*,ca_frame*);
int ca_pack_reply_rf(rf_frame_t*,uint8_t slot,uint8_t seq,uint8_t op,const ca_reply*);
int ca_unpack_reply_rf(const rf_frame_t*,uint8_t bound_slot,uint8_t seq,uint8_t op,ca_reply*);
#endif
