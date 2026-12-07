/* wrk_net.h: Public entry and wire protocol constants for gaveld member mode
 * (S14c). Zero crypto in C; zero platform feature macros.
 */
#ifndef GAVEL_WRK_NET_H
#define GAVEL_WRK_NET_H

#include <stdint.h>

enum {
  WRK_WIRE_MAGIC = 0x4756574bu, /* "GVWK" */
  WRK_WIRE_VER = 1u,
  WRK_FRAME_HDR_BYTES = 40u,
  WRK_FRAME_WORDS_MAX = 131072u
};

typedef enum {
  WRK_MSG_HELLO = 0x0000u,
  WRK_MSG_BASE_OT_PUB = 0x0101u,
  WRK_MSG_BASE_OT_B = 0x0102u,
  WRK_MSG_KOS_U = 0x0201u,
  WRK_MSG_KOS_CHI_SEED = 0x0202u,
  WRK_MSG_KOS_CHECK = 0x0203u,
  WRK_MSG_HA_D_BIT = 0x0301u,
  WRK_MSG_HA_E_BIT = 0x0302u,
  WRK_MSG_LA_D_BLK = 0x0303u,
  WRK_MSG_LA_PHI_COMMIT = 0x0304u,
  WRK_MSG_LA_PHI_OPEN = 0x0305u,
  WRK_MSG_COIN_COMMIT = 0x0306u,
  WRK_MSG_COIN_OPEN = 0x0307u,
  WRK_MSG_BUCKET_OPEN = 0x0308u,
  WRK_MSG_AND_PREP_OPEN = 0x0401u,
  WRK_MSG_GARBLED_GATE = 0x0402u,
  WRK_MSG_INPUT_MASK_OPEN = 0x0501u,
  WRK_MSG_INPUT_XHAT = 0x0502u,
  WRK_MSG_INPUT_LABEL = 0x0503u,
  WRK_MSG_OUTPUT_MASK_OPEN = 0x0504u
} WrkMsgType;

int gaveld_member_main(int argc, char **argv);

#endif
