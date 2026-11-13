/*
 * Copyright 2014, 2015 AASHTO/ITE/NEMA.
 * American Association of State Highway and Transportation Officials,
 * Institute of Transportation Engineers and
 * National Electrical Manufacturers Association.
 *
 * This file is part of the Advanced Transportation Controller (ATC)
 * Application Programming Interface Reference Implementation (APIRI).
 *
 * The APIRI is free software: you can redistribute it and/or modify
 * it under the terms of the GNU Lesser General Public License as
 * published by the Free Software Foundation, either version 2.1 of the
 * License, or (at your option) any later version.
 *
 * The APIRI is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with the APIRI.  If not, see <http://www.gnu.org/licenses/>.
 */

/*****************************************************************************/
/*

This file contains all definitions for the FIOMAN.

*/
/*****************************************************************************/

#ifndef _FIOFRAME_H_
#define _FIOFRAME_H_

/*  Include section.
-----------------------------------------------------------------------------*/

/* System includes. */

/* Local includes. */
#include "fioman.h"

/*  Definition section.
-----------------------------------------------------------------------------*/
/*  Module public structure/enum definition.*/

/* Frame #defines */
#define FIOMAN_MAX_TX_FRAME_SIZE (1024)
#define FIOMAN_MAX_RX_FRAME_SIZE (1024)

/* NEMA TS2 Frames */
#define FIOMAN_FRAME_NO_0 (0)
#define FIOMAN_FRAME_NO_0_SIZE (16)
#define FIOMAN_FRAME_NO_1 (1)
#define FIOMAN_FRAME_NO_1_SIZE (3)
#define FIOMAN_FRAME_NO_3 (3)
#define FIOMAN_FRAME_NO_3_SIZE (3)
#define FIOMAN_FRAME_NO_9 (9)
#define FIOMAN_FRAME_NO_9_SIZE (12)
#define FIOMAN_FRAME_NO_10 (10)
#define FIOMAN_FRAME_NO_11 (11)
#define FIOMAN_FRAME_NO_10_SIZE (11) /* addr + ctrl + frame 10 def */
#define FIOMAN_FRAME_NO_12 (12)
#define FIOMAN_FRAME_NO_13 (13)
#define FIOMAN_FRAME_NO_12_SIZE (8) /* addr + ctrl + frame 12 def */
#define FIOMAN_FRAME_NO_18 (18)
#define FIOMAN_FRAME_NO_18_SIZE (3)
#define FIOMAN_FRAME_NO_20 (20)
#define FIOMAN_FRAME_NO_21 (21)
#define FIOMAN_FRAME_NO_22 (22)
#define FIOMAN_FRAME_NO_23 (23)
#define FIOMAN_FRAME_NO_20_SIZE (3)
#define FIOMAN_FRAME_NO_24 (24)
#define FIOMAN_FRAME_NO_25 (25)
#define FIOMAN_FRAME_NO_26 (26)
#define FIOMAN_FRAME_NO_27 (27)
#define FIOMAN_FRAME_NO_24_SIZE (4)

#define FIOMAN_FRAME_NO_128 (128)
#define FIOMAN_FRAME_NO_128_SIZE (3)
#define FIOMAN_FRAME_NO_129 (129)
#define FIOMAN_FRAME_NO_129_SIZE (13)
#define FIOMAN_FRAME_NO_131 (131)
#define FIOMAN_FRAME_NO_131_SIZE (23)
#define FIOMAN_FRAME_NO_138 (138)
#define FIOMAN_FRAME_NO_139 (139)
#define FIOMAN_FRAME_NO_140 (140)
#define FIOMAN_FRAME_NO_141 (141)
#define FIOMAN_FRAME_NO_138_SIZE (8)
#define FIOMAN_FRAME_NO_148 (148)
#define FIOMAN_FRAME_NO_149 (149)
#define FIOMAN_FRAME_NO_150 (150)
#define FIOMAN_FRAME_NO_151 (151)
#define FIOMAN_FRAME_NO_148_SIZE (39)
#define FIOMAN_FRAME_NO_152 (152)
#define FIOMAN_FRAME_NO_153 (153)
#define FIOMAN_FRAME_NO_154 (154)
#define FIOMAN_FRAME_NO_155 (155)
#define FIOMAN_FRAME_NO_152_SIZE (19)
/* CalTrans/ITS/NEMA TS1 Frames */
#define FIOMAN_FRAME_NO_49 (49)
#define FIOMAN_FRAME_NO_49_SIZE (4) /* addr + ctrl + frame 49 def */
#define FIOMAN_FRAME_NO_51 (51)
#define FIOMAN_FRAME_NO_51_SIZE (196) /* addr + ctrl + frame 51 def */
#define FIOMAN_FRAME_NO_51_EXT_SIZE                                            \
  (196 + 168) /* addr + ctrl + frame 51 ext def */
#define FIOMAN_FRAME_NO_52 (52)
#define FIOMAN_FRAME_NO_52_SIZE (3) /* addr + ctrl + frame 52 def */
#define FIOMAN_FRAME_NO_53 (53)
#define FIOMAN_FRAME_NO_53_SIZE (3) /* addr + ctrl + frame 53 def */
#define FIOMAN_FRAME_NO_54 (54)
#define FIOMAN_FRAME_NO_54_SIZE (4) /* addr + ctrl + frame 54 def */
#define FIOMAN_FRAME_NO_55 (55)
#define FIOMAN_FRAME_NO_55_SIZE (19) /* addr + ctrl + frame 55 def */
#define FIOMAN_FRAME_NO_55_EXT_SIZE                                            \
  (19 + 10) /* addr + ctrl + frame 55 ext def */
#define FIOMAN_FRAME_NO_60 (60)
#define FIOMAN_FRAME_NO_60_SIZE (3) /* addr + ctrl + frame 60 def */
#define FIOMAN_FRAME_NO_61 (61)
#define FIOMAN_FRAME_NO_61_SIZE (16) /* addr + ctrl + frame 61 def */
#define FIOMAN_FRAME_NO_62 (62)
#define FIOMAN_FRAME_NO_62_SIZE (4) /* addr + ctrl + frame 62 def */
#define FIOMAN_FRAME_NO_65 (65)
#define FIOMAN_FRAME_NO_65_SIZE (3) /* addr + ctrl + frame 65 def */
#define FIOMAN_FRAME_NO_66 (66)
#define FIOMAN_FRAME_NO_66_SIZE (10) /* addr + ctrl + frame 66 def */
#define FIOMAN_FRAME_NO_67 (67)
#define FIOMAN_FRAME_NO_67_SIZE (16) /* addr + ctrl + frame 67 def */
#define FIOMAN_FRAME_NO_80 (80)
#define FIOMAN_FRAME_NO_80_SIZE (3) /* addr + ctrl + frame 80 def */
#define FIOMAN_FRAME_NO_81 (81)
#define FIOMAN_FRAME_NO_81_SIZE (16) /* addr + ctrl + frame 81 def */
#define FIOMAN_FRAME_NO_82 (82)
#define FIOMAN_FRAME_NO_82_SIZE (3) /* addr + ctrl + frame 82 def */
#define FIOMAN_FRAME_NO_83 (83)
#define FIOMAN_FRAME_NO_83_SIZE (16) /* addr + ctrl + frame 83 def */

#define FIOMAN_FRAME_NO_177 (177)
#define FIOMAN_FRAME_NO_177_SIZE (10) /* addr + ctrl + frame 177 def */
#define FIOMAN_FRAME_NO_179 (179)
#define FIOMAN_FRAME_NO_179_SIZE (4) /* addr + ctrl + frame 179 def */
#define FIOMAN_FRAME_NO_180 (180)
#define FIOMAN_FRAME_NO_180_SIZE (22) /* addr + ctrl + frame 180 def */
#define FIOMAN_FRAME_NO_181 (181)
#define FIOMAN_FRAME_NO_181_SIZE (22) /* addr + ctrl + frame 181 def */
#define FIOMAN_FRAME_NO_182 (182)
#define FIOMAN_FRAME_NO_182_SIZE (775) /* addr + ctrl + frame 182 def */
#define FIOMAN_FRAME_NO_183 (183)
#define FIOMAN_FRAME_NO_183_SIZE (4) /* addr + ctrl + frame 183 def */
#define FIOMAN_FRAME_NO_188 (188)
#define FIOMAN_FRAME_NO_188_SIZE (4) /* addr + ctrl + frame 188 def */
#define FIOMAN_FRAME_NO_189 (189)
#define FIOMAN_FRAME_NO_189_SIZE (180) /* addr + ctrl + frame 189 def */
#define FIOMAN_FRAME_NO_190 (190)
#define FIOMAN_FRAME_NO_190_SIZE (3) /* addr + ctrl + frame 190 def */
#define FIOMAN_FRAME_NO_193 (193)
#define FIOMAN_FRAME_NO_193_SIZE (515) /* addr + ctrl + frame 193 def */
#define FIOMAN_FRAME_NO_195 (195)
#define FIOMAN_FRAME_NO_195_SIZE                                               \
  (26) /* addr + ctrl + frame 195 def */
#define FIOMAN_FRAME_NO_208 (208)
#define FIOMAN_FRAME_NO_208_SIZE (44) /* addr + ctrl + frame 208 def */
#define FIOMAN_FRAME_NO_209 (209)
#define FIOMAN_FRAME_NO_209_SIZE (251) /* addr + ctrl + frame 209 def */
#define FIOMAN_FRAME_NO_210 (210)
#define FIOMAN_FRAME_NO_210_SIZE (515) /* addr + ctrl + frame 210 def */
#define FIOMAN_FRAME_NO_211_SIZE (371) /* addr + ctrl + frame 211 def */

#define FIOMAN_FRAME_NO_211 (211)
#define FIOMAN_FRAME_NO_211_SIZE (371) /* addr + ctrl + frame 211 def */

/*  Global section.
-----------------------------------------------------------------------------*/
extern const FIOMSG_TX_FRAME frame_49_init;
extern const FIOMSG_TX_FRAME frame_51_init;
extern const FIOMSG_TX_FRAME frame_51_ext_init;
extern const FIOMSG_TX_FRAME frame_52_init;
extern const FIOMSG_TX_FRAME frame_53_init;
extern const FIOMSG_TX_FRAME frame_54_init;
extern const FIOMSG_TX_FRAME frame_55_init;
extern const FIOMSG_TX_FRAME frame_55_ext_init;
extern const FIOMSG_TX_FRAME frame_60_init;
extern const FIOMSG_TX_FRAME frame_61_init;
extern const FIOMSG_TX_FRAME frame_62_init;
extern const FIOMSG_TX_FRAME frame_66_init;
extern const FIOMSG_TX_FRAME frame_67_init;
extern const FIOMSG_TX_FRAME frame_80_init;
extern const FIOMSG_TX_FRAME frame_81_init;
extern const FIOMSG_TX_FRAME frame_82_init;
extern const FIOMSG_TX_FRAME frame_83_init;
extern const FIOMSG_TX_FRAME frame_0_init;
extern const FIOMSG_TX_FRAME frame_1_init;
extern const FIOMSG_TX_FRAME frame_3_init;
extern const FIOMSG_TX_FRAME frame_9_init;
extern const FIOMSG_TX_FRAME frame_10_11_init;
extern const FIOMSG_TX_FRAME frame_12_13_init;
extern const FIOMSG_TX_FRAME frame_18_init;
extern const FIOMSG_TX_FRAME frame_20_23_init;
extern const FIOMSG_TX_FRAME frame_24_27_init;
extern const FIOMSG_TX_FRAME frame_12_13_init;

extern const FIOMSG_RX_FRAME frame_138_141_init;
extern const FIOMSG_RX_FRAME frame_148_151_init;
extern const FIOMSG_RX_FRAME frame_152_155_init;
extern const FIOMSG_RX_FRAME frame_177_init;
extern const FIOMSG_RX_FRAME frame_179_init;
extern const FIOMSG_RX_FRAME frame_180_init;
extern const FIOMSG_RX_FRAME frame_181_init;
extern const FIOMSG_RX_FRAME frame_182_init;
extern const FIOMSG_RX_FRAME frame_183_init;
extern const FIOMSG_RX_FRAME frame_188_init;
extern const FIOMSG_RX_FRAME frame_189_init;
extern const FIOMSG_RX_FRAME frame_190_init;
extern const FIOMSG_RX_FRAME frame_195_init;
extern const FIOMSG_RX_FRAME frame_208_init;
extern const FIOMSG_RX_FRAME frame_209_init;
extern const FIOMSG_RX_FRAME frame_210_init;
extern const FIOMSG_RX_FRAME frame_211_init;
extern const FIOMSG_RX_FRAME frame_128_init;
extern const FIOMSG_RX_FRAME frame_129_init;
extern const FIOMSG_RX_FRAME frame_131_init;

/*  Public Interface section.
-----------------------------------------------------------------------------*/
u8 device_to_addr(FIO_DEVICE_TYPE device_type);

static __always_inline void *
fioman_ready_tx_frame(FIOMAN_SYS_FIOD *p_sys_fiod, int frame_no,
                      const FIOMSG_TX_FRAME *frame_init)
{
  FIOMSG_TX_FRAME *p_tx;

  /* -1: one payload byte is already in FIOMSG_TX_FRAME */
  p_tx = kzalloc(sizeof(FIOMSG_TX_FRAME) - 1 + frame_init->len, GFP_KERNEL);
  if (!p_tx)
    return ERR_PTR(-ENOMEM);

  memcpy(p_tx, frame_init, sizeof(*frame_init));
  FIOMSG_PAYLOAD(p_tx)->frame_addr = device_to_addr(p_sys_fiod->fiod.fiod);
  FIOMSG_PAYLOAD(p_tx)->frame_ctrl = 0x83;
  FIOMSG_PAYLOAD(p_tx)->frame_no = frame_no;
  INIT_LIST_HEAD(&p_tx->elem);
  p_tx->when = fiomsg_tx_frame_when(p_tx->cur_freq,
                                    true); /* Set when to send first frame */
  p_tx->fioman_context = p_sys_fiod;
  p_tx->fiod = p_sys_fiod->fiod;
  if (p_sys_fiod->frame_frequency_table[frame_no] == -1)
    p_sys_fiod->frame_frequency_table[frame_no] = p_tx->cur_freq;
  return p_tx;
}

static __always_inline void *
fioman_ready_rx_frame(FIOMAN_SYS_FIOD *p_sys_fiod, int frame_no,
                      const FIOMSG_RX_FRAME *frame_init)
{
  FIOMSG_RX_FRAME *p_rx;

  /* -1 is for the one byte of frame payload defined in FIOMSG_RX_FRAME */
  p_rx = kzalloc(sizeof(FIOMSG_RX_FRAME) - 1 + frame_init->len, GFP_KERNEL);
  if (!p_rx)
    return ERR_PTR(-ENOMEM);

  memcpy(p_rx, frame_init, sizeof(*frame_init));
  FIOMSG_PAYLOAD(p_rx)->frame_no = frame_no;
  INIT_LIST_HEAD(&p_rx->elem);
  memset(&p_rx->info, 0, sizeof(FIO_FRAME_INFO));
  p_rx->info.frequency = FIO_HZ_10;
  p_rx->resp = false;
  p_rx->fioman_context = p_sys_fiod;
  p_rx->fiod = p_sys_fiod->fiod.fiod;
  p_rx->notify_async_queue = NULL;

  return p_rx;
}

void *fioman_ready_generic_tx_frame(FIOMAN_SYS_FIOD *, int,
                                    unsigned char __user *, unsigned int count);
void *fioman_ready_generic_rx_frame(FIOMAN_SYS_FIOD *, u8);

/* FIOMAN TX update functions */
void fioman_tx_frame_49(FIOMSG_TX_FRAME *);
void fioman_tx_frame_51(FIOMSG_TX_FRAME *);
void fioman_tx_frame_52(FIOMSG_TX_FRAME *);
void fioman_tx_frame_53(FIOMSG_TX_FRAME *);
void fioman_tx_frame_54(FIOMSG_TX_FRAME *);
void fioman_tx_frame_55(FIOMSG_TX_FRAME *);
void fioman_tx_frame_61(FIOMSG_TX_FRAME *);
void fioman_tx_frame_62(FIOMSG_TX_FRAME *);
void fioman_tx_frame_66(FIOMSG_TX_FRAME *);
void fioman_tx_frame_67(FIOMSG_TX_FRAME *);
void fioman_tx_frame_81(FIOMSG_TX_FRAME *);
void fioman_tx_frame_83(FIOMSG_TX_FRAME *);
void fioman_tx_frame_9(FIOMSG_TX_FRAME *);
void fioman_tx_frame_0(FIOMSG_TX_FRAME *);
void fioman_tx_frame_10_11(FIOMSG_TX_FRAME *);
void fioman_tx_frame_12_13(FIOMSG_TX_FRAME *);

/* FIOMAN RX update functions */
void fioman_rx_frame_129(FIOMSG_RX_FRAME *);
void fioman_rx_frame_131(FIOMSG_RX_FRAME *);
void fioman_rx_frame_138_141(FIOMSG_RX_FRAME *);
void fioman_rx_frame_148_151(FIOMSG_RX_FRAME *);
void fioman_rx_frame_177(FIOMSG_RX_FRAME *);
void fioman_rx_frame_179(FIOMSG_RX_FRAME *);
void fioman_rx_frame_180(FIOMSG_RX_FRAME *);
void fioman_rx_frame_181(FIOMSG_RX_FRAME *);
void fioman_rx_frame_182(FIOMSG_RX_FRAME *);
void fioman_rx_frame_183(FIOMSG_RX_FRAME *);
void fioman_rx_frame_188(FIOMSG_RX_FRAME *);
void fioman_rx_frame_189(FIOMSG_RX_FRAME *);
void fioman_rx_frame_195(FIOMSG_RX_FRAME *);
void fioman_rx_frame_209(FIOMSG_RX_FRAME *);
void fioman_rx_frame_211(FIOMSG_RX_FRAME *);

#endif /* #ifndef _FIOFRAME_H_ */

/*****************************************************************************/
/*

REVISION HISTORY:
$Log$

*/
/*****************************************************************************/
