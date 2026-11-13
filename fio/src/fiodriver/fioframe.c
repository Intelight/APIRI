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

FIOFRAME Code Module.

*/
/*****************************************************************************/

/*  Include section.
-----------------------------------------------------------------------------*/
/* System includes. */
#include	<linux/errno.h>		/* Errno Definitions */
#include	<linux/err.h>
#include	<linux/slab.h>		/* Memory Definitions */
#include	<linux/time.h>
#include	<linux/uaccess.h>		/* User Space Access Definitions */
#include  <linux/version.h>
/* Local includes. */
#include	"fiomsg.h"
#include	"fioframe.h"

/*  Definition section.
-----------------------------------------------------------------------------*/
extern struct list_head	fioman_fiod_list;
extern int fiomsg_get_hertz(FIO_HZ freq);
extern FIOMSG_TIME fiomsg_tx_frame_when(FIO_HZ freq, bool align);
extern int local_time_offset;
extern FIOMSG_PORT	fio_port_table[ FIO_PORTS_MAX ];
extern FIOMSG_TX_FRAME *fioman_get_tx_frame(FIOMAN_SYS_FIOD *, int);
extern FIOMSG_TX_FRAME *fioman_remove_frame(FIOMAN_SYS_FIOD *, int);

/*  Global section.
-----------------------------------------------------------------------------*/

/* Frame 49: Request Module Status */
const FIOMSG_TX_FRAME frame_49_init =
{
	.def_freq	= FIO_HZ_10,
	.cur_freq	= FIO_HZ_10,
	.tx_func	= fioman_tx_frame_49,
	.resp		= true,
	.len		= FIOMAN_FRAME_NO_49_SIZE
};

/* Frame 51: Configure Input Filtering */
const FIOMSG_TX_FRAME frame_51_init =
{
	.def_freq	= FIO_HZ_ONCE,
	.cur_freq	= FIO_HZ_10,
	.tx_func	= fioman_tx_frame_51,
	.resp		= true,
	.len		= FIOMAN_FRAME_NO_51_SIZE
};

/* Frame 51: Configure Input Filtering (FIOTS1/FIOTS2) */
const FIOMSG_TX_FRAME frame_51_ext_init =
{
	.def_freq	= FIO_HZ_ONCE,
	.cur_freq	= FIO_HZ_10,
	.tx_func	= fioman_tx_frame_51,
	.resp		= true,
	.len		= FIOMAN_FRAME_NO_51_EXT_SIZE
};

/* Frame 52: Poll Raw Input Data */
const FIOMSG_TX_FRAME frame_52_init =
{
	.def_freq	= FIO_HZ_10,
	.cur_freq	= FIO_HZ_10,
	.tx_func	= fioman_tx_frame_52,
	.resp		= true,
	.len		= FIOMAN_FRAME_NO_52_SIZE
};

/* Frame 53: Poll Filtered Input Data */
const FIOMSG_TX_FRAME frame_53_init =
{
	.def_freq	= FIO_HZ_10,
	.cur_freq	= FIO_HZ_10,
	.tx_func	= fioman_tx_frame_53,
	.resp		= true,
	.len		= FIOMAN_FRAME_NO_53_SIZE
};

/* Frame 54: Poll Filtered Input Data */
const FIOMSG_TX_FRAME frame_54_init =
{
	.def_freq	= FIO_HZ_10,
	.cur_freq	= FIO_HZ_10,
	.tx_func	= fioman_tx_frame_54,
	.resp		= true,
	.len		= FIOMAN_FRAME_NO_54_SIZE
};

/* Frame 55: Set Outputs Command */
const FIOMSG_TX_FRAME frame_55_init =
{
	.def_freq	= FIO_HZ_10,
	.cur_freq	= FIO_HZ_10,
	.tx_func	= fioman_tx_frame_55,
	.resp		= true,
	.len		= FIOMAN_FRAME_NO_55_SIZE
};

/* Frame 55: Set Outputs Command (FIOTS1/FIOTS2) */
const FIOMSG_TX_FRAME frame_55_ext_init =
{
	.def_freq	= FIO_HZ_10,
	.cur_freq	= FIO_HZ_10,
	.tx_func	= fioman_tx_frame_55,
	.resp		= true,
	.len		= FIOMAN_FRAME_NO_55_EXT_SIZE
};

/* Frame 60: Module Identification */
const FIOMSG_TX_FRAME frame_60_init =
{
	.def_freq	= FIO_HZ_ONCE,
	.cur_freq	= FIO_HZ_ONCE,
	.resp		= true,
	.len		= FIOMAN_FRAME_NO_60_SIZE
};

/* Frame 61: Switch Pack Drivers/CMU Status Request */
const FIOMSG_TX_FRAME frame_61_init =
{
	.def_freq	= FIO_HZ_10,
	.cur_freq	= FIO_HZ_10,
	.tx_func	= fioman_tx_frame_61,
	.resp		= true,
	.len		= FIOMAN_FRAME_NO_61_SIZE
};

/* Frame 62: Set Outputs Command */
const FIOMSG_TX_FRAME frame_62_init =
{
	.def_freq	= FIO_HZ_10,
	.cur_freq	= FIO_HZ_10,
	.tx_func	= fioman_tx_frame_62,
	.resp		= true,
	.len		= FIOMAN_FRAME_NO_62_SIZE
};

/* Frame 66: Time and Date Command */
const FIOMSG_TX_FRAME frame_66_init =
{
	.fiod		= {.fiod = FIOD_ALL},
	.def_freq	= FIO_HZ_1,
	.cur_freq	= FIO_HZ_1,
	.tx_func	= fioman_tx_frame_66,
	.resp		= false,
	.len		= FIOMAN_FRAME_NO_66_SIZE
};

/* Frame 67: Switch Pack Drivers/Short Status Request */
const FIOMSG_TX_FRAME frame_67_init =
{
	.def_freq	= FIO_HZ_10,
	.cur_freq	= FIO_HZ_10,
	.tx_func	= fioman_tx_frame_67,
	.resp		= true,
	.len		= FIOMAN_FRAME_NO_67_SIZE
};

/* Frame 80: SIU/CMU Module Description Request */
const FIOMSG_TX_FRAME frame_80_init =
{
	.def_freq	= FIO_HZ_ONCE,
	.cur_freq	= FIO_HZ_ONCE,
	.resp		= true,
	.len		= FIOMAN_FRAME_NO_80_SIZE
};

/* Frame 81: Switch Pack Drivers/CMU Status Request */
const FIOMSG_TX_FRAME frame_81_init =
{
	.def_freq	= FIO_HZ_10,
	.cur_freq	= FIO_HZ_10,
	.tx_func	= fioman_tx_frame_81,
	.resp		= true,
	.len		= FIOMAN_FRAME_NO_81_SIZE
};

/* Frame 82: CMU Datakey Read Request */
const FIOMSG_TX_FRAME frame_82_init =
{
	.def_freq	= FIO_HZ_ONCE,
	.cur_freq	= FIO_HZ_ONCE,
	.resp		= true,
	.len		= FIOMAN_FRAME_NO_82_SIZE
};

/* Frame 83: Switch Pack Drivers/CMU Status Request */
const FIOMSG_TX_FRAME frame_83_init =
{
	.def_freq	= FIO_HZ_10,
	.cur_freq	= FIO_HZ_10,
	.tx_func	= fioman_tx_frame_83,
	.resp		= true,
	.len		= FIOMAN_FRAME_NO_83_SIZE
};

/* Frame 9: Time and Date Command */
const FIOMSG_TX_FRAME frame_9_init =
{
	.fiod		= {.fiod = FIOD_ALL},
	.def_freq	= FIO_HZ_1,
	.cur_freq	= FIO_HZ_1,
	.tx_func	= fioman_tx_frame_9,
	.resp		= false,
	.len		= FIOMAN_FRAME_NO_9_SIZE
};

/* Frame 0: Load switch drivers */
const FIOMSG_TX_FRAME frame_0_init =
{
	.def_freq	= FIO_HZ_10,
	.cur_freq	= FIO_HZ_10,
	.tx_func	= fioman_tx_frame_0,
	.resp		= true,
	.len		= FIOMAN_FRAME_NO_0_SIZE
};

/* Frame 1: MMU Inputs/Status Request */
const FIOMSG_TX_FRAME frame_1_init =
{
	.def_freq	= FIO_HZ_10,
	.cur_freq	= FIO_HZ_10,
	.resp		= true,
	.len		= FIOMAN_FRAME_NO_1_SIZE
};

/* Frame 3: MMU Programming Request */
const FIOMSG_TX_FRAME frame_3_init =
{
	.def_freq	= FIO_HZ_1,
	.cur_freq	= FIO_HZ_1,
	.resp		= true,
	.len		= FIOMAN_FRAME_NO_3_SIZE
};

/* Frame 10/11: Set Outputs/Poll Inputs TFBIU 1&2 */
const FIOMSG_TX_FRAME frame_10_11_init =
{
	.def_freq	= FIO_HZ_10,
	.cur_freq	= FIO_HZ_10,
	.tx_func	= fioman_tx_frame_10_11,
	.resp		= true,
	.len		= FIOMAN_FRAME_NO_10_SIZE
};

/* Frame 12/13: Set Outputs/Poll Inputs TFBIU 3&4 */
const FIOMSG_TX_FRAME frame_12_13_init =
{
	.def_freq	= FIO_HZ_10,
	.cur_freq	= FIO_HZ_10,
	.tx_func	= fioman_tx_frame_12_13,
	.resp		= true,
	.len		= FIOMAN_FRAME_NO_12_SIZE
};

/* Frame 18: Outputs transfer frame */
const FIOMSG_TX_FRAME frame_18_init =
{
	.fiod		= {.fiod = FIOD_ALL},
	.def_freq	= FIO_HZ_10,
	.cur_freq	= FIO_HZ_10,
	.resp		= false,
	.len		= FIOMAN_FRAME_NO_18_SIZE
};

/* Frame 20_23: BIU Call Data Request*/
const FIOMSG_TX_FRAME frame_20_23_init =
{
	.def_freq	= FIO_HZ_10,
	.cur_freq	= FIO_HZ_10,
	.resp		= true,
	.len		= FIOMAN_FRAME_NO_20_SIZE
};

/* Frame 24_27: BIU Reset/Diagnostic Request */
const FIOMSG_TX_FRAME frame_24_27_init =
{
	.def_freq	= FIO_HZ_1,
	.cur_freq	= FIO_HZ_1,
	.resp		= true,
	.len		= FIOMAN_FRAME_NO_24_SIZE
};

const FIOMSG_RX_FRAME frame_138_141_init =
{
	.info.frequency = FIO_HZ_10,
	.rx_func 	= fioman_rx_frame_138_141,
	.len		= FIOMAN_FRAME_NO_138_SIZE
};

const FIOMSG_RX_FRAME frame_148_151_init =
{
	.info.frequency = FIO_HZ_10,
	.rx_func 	= fioman_rx_frame_148_151,
	.len		= FIOMAN_FRAME_NO_148_SIZE
};

const FIOMSG_RX_FRAME frame_152_155_init =
{
	.info.frequency = FIO_HZ_10,
	.rx_func 	= NULL,
	.len		= FIOMAN_FRAME_NO_1_SIZE
};

const FIOMSG_RX_FRAME frame_177_init =
{
	.info.frequency = FIO_HZ_10,
	.rx_func 	= fioman_rx_frame_177,
	.len		= FIOMAN_FRAME_NO_177_SIZE
};

const FIOMSG_RX_FRAME frame_179_init =
{
	.info.frequency = FIO_HZ_10,
	.rx_func 	= fioman_rx_frame_179,
	.len		= FIOMAN_FRAME_NO_179_SIZE
};

const FIOMSG_RX_FRAME frame_180_init =
{
	.info.frequency = FIO_HZ_10,
	.rx_func 	= fioman_rx_frame_180,
	.len		= FIOMAN_FRAME_NO_180_SIZE
};

const FIOMSG_RX_FRAME frame_181_init =
{
	.info.frequency = FIO_HZ_10,
	.rx_func 	= fioman_rx_frame_181,
	.len		= FIOMAN_FRAME_NO_181_SIZE
};

const FIOMSG_RX_FRAME frame_182_init =
{
	.info.frequency = FIO_HZ_10,
	.rx_func 	= fioman_rx_frame_182,
	.len		= FIOMAN_FRAME_NO_182_SIZE
};

const FIOMSG_RX_FRAME frame_183_init =
{
	.info.frequency = FIO_HZ_10,
	.rx_func 	= fioman_rx_frame_183,
	.len		= FIOMAN_FRAME_NO_183_SIZE
};

const FIOMSG_RX_FRAME frame_188_init =
{
	.info.frequency = FIO_HZ_10,
	.rx_func 	= fioman_rx_frame_188,
	.len		= FIOMAN_FRAME_NO_188_SIZE
};

const FIOMSG_RX_FRAME frame_189_init =
{
	.info.frequency = FIO_HZ_10,
	.rx_func 	= fioman_rx_frame_189,
	.len		= FIOMAN_FRAME_NO_189_SIZE
};

const FIOMSG_RX_FRAME frame_208_init =
{
	.info.frequency = FIO_HZ_10,
	.rx_func 	= NULL,
	.len		= FIOMAN_FRAME_NO_208_SIZE
};

const FIOMSG_RX_FRAME frame_209_init =
{
	.info.frequency = FIO_HZ_10,
	.rx_func 	= fioman_rx_frame_209,
	.len		= FIOMAN_FRAME_NO_209_SIZE
};

const FIOMSG_RX_FRAME frame_210_init =
{
	.info.frequency = FIO_HZ_10,
	.rx_func 	= NULL,
	.len		= FIOMAN_FRAME_NO_210_SIZE
};

const FIOMSG_RX_FRAME frame_211_init =
{
	.info.frequency = FIO_HZ_10,
	.rx_func 	= fioman_rx_frame_211,
	.len		= FIOMAN_FRAME_NO_211_SIZE
};

const FIOMSG_RX_FRAME frame_190_init =
{
	.info.frequency = FIO_HZ_10,
	.rx_func 	= NULL,
	.len		= FIOMAN_FRAME_NO_190_SIZE
};

const FIOMSG_RX_FRAME frame_195_init =
{
	.info.frequency = FIO_HZ_10,
	.rx_func 	= fioman_rx_frame_195,
	.len		= FIOMAN_FRAME_NO_195_SIZE
};

const FIOMSG_RX_FRAME frame_128_init =
{
	.info.frequency = FIO_HZ_10,
	.rx_func 	= NULL,
	.len		= FIOMAN_FRAME_NO_128_SIZE
};

const FIOMSG_RX_FRAME frame_129_init =
{
	.info.frequency = FIO_HZ_10,
	.rx_func 	= fioman_rx_frame_129,
	.len		= FIOMAN_FRAME_NO_129_SIZE
};

const FIOMSG_RX_FRAME frame_131_init =
{
	.info.frequency = FIO_HZ_1,
	.rx_func 		= fioman_rx_frame_131,
	.len			= FIOMAN_FRAME_NO_131_SIZE
};

/*  Private API declaration (prototype) section.
-----------------------------------------------------------------------------*/


/*  Public API interface section.
-----------------------------------------------------------------------------*/


/*  Private API implementation section.
-----------------------------------------------------------------------------*/
#if LINUX_VERSION_CODE < KERNEL_VERSION(5, 0, 0)
#define TIMESTRUCT timeval
#define TIME_GET_TS(ts) do_gettimeofday(&ts)
#define TIME_TO_TM(ts, tm) time_to_tm(ts.tv_sec, local_time_offset, &tm)
#define TIME_GET_TENTHS(ts) ts.tv_usec/100000L
#else
#define TIMESTRUCT timespec64
#define TIME_GET_TS(ts) ktime_get_real_ts64(&ts)
#define TIME_TO_TM(ts, tm) time64_to_tm(ts.tv_sec, local_time_offset, &tm)
#define TIME_GET_TENTHS(ts) ts.tv_nsec/100000000L
#endif

u8 device_to_addr( FIO_DEVICE_TYPE device_type )
{
	u8	frame_addr = 20;	/* Default for 2070-2A, 2070-8, 2070-2N */

	if ((device_type >= FIOINSIU1) && (device_type <= FIOINSIU5))
		/* Input SIU */
		frame_addr = (device_type - FIOINSIU1) + 9;
	else if ( (device_type >= FIOOUT6SIU1) && (device_type <= FIOOUT6SIU4) )
		/* 6 Pack Output SIU */
		frame_addr = ((device_type - FIOOUT6SIU1 +1) % 4) + 4;
	else if ( device_type == FIOOUT14SIU1 )
		/* 14 Pack Output SIU1 */
		frame_addr = 1;
	else if ( device_type == FIOOUT14SIU2 )
		/* 14 Pack Output SIU2 */
		frame_addr = 3;
	else if ( device_type == FIOCMU )
		/* ITS CMU */
		frame_addr = 15;
	else if ( (device_type >= FIODR1) && (device_type <= FIODR8) )
		/* TS2 Detector BIU */
		frame_addr = (device_type - FIODR1) + 8;
	else if ( (device_type >= FIOTF1) && (device_type <= FIOTF8) )
		/* TS2 TF BIU */
		frame_addr = (device_type - FIOTF1);
	else if ( device_type == FIOMMU )
		/* TS2 MMU */
		frame_addr = 16;

	return frame_addr;
}
/*****************************************************************************/

/*****************************************************************************/
/*
This function is used to ready a generic request frame
*/
/*****************************************************************************/
void *
fioman_ready_generic_tx_frame
(
	FIOMAN_SYS_FIOD	*p_sys_fiod,		/* FIOD of destined frame */
	int frame_no,
	unsigned char __user *payload,
	unsigned int count
)
{
	FIOMSG_TX_FRAME	*p_tx;		/* Ptr of frame buffer */

	/* kalloc the actual frame for this port */
	/* -1 is for the one byte of frame payload defined in FIOMSG_TX_FRAME */
	if ( ( p_tx = (FIOMSG_TX_FRAME *)kzalloc( sizeof( FIOMSG_TX_FRAME ) - 1
			+ count + 3, GFP_KERNEL ) ) )
	{
		/* kmalloc succeeded, therefore init buffer */
		p_sys_fiod->frame_frequency_table[frame_no] = p_tx->cur_freq
			= p_tx->def_freq = FIO_HZ_ONCE;
		p_tx->resp = true;
		p_tx->len = count + 3;
		FIOMSG_PAYLOAD( p_tx )->frame_addr = device_to_addr(p_sys_fiod->fiod.fiod);
		FIOMSG_PAYLOAD( p_tx )->frame_ctrl = 0x83;
		FIOMSG_PAYLOAD( p_tx )->frame_no = frame_no;
		INIT_LIST_HEAD( &p_tx->elem );
		p_tx->when = FIOMSG_CURRENT_TIME;		/* Set when to send frame */
		p_tx->fioman_context = (void *)p_sys_fiod;
		p_tx->fiod = p_sys_fiod->fiod;
		copy_from_user(FIOMSG_PAYLOAD(p_tx)->frame_info, payload, count);
	}
	else
	{
		/* Could not kalloc */
		return ( ERR_PTR( -ENOMEM ) );
	}

	/* Return what we prepared */
	return ( (void *)p_tx );
}

/*****************************************************************************/
/*
This function is called when a frame 49 is to be TX'ed.
*/
/*****************************************************************************/

void
fioman_tx_frame_49
(
	FIOMSG_TX_FRAME		*p_tx_frame		/* Frame about to be sent */
)
{
	FIOMAN_SYS_FIOD		*p_sys_fiod;	/* For access to System info */
	/* Copy status reset bits */
	/* Get access to system info */
	p_sys_fiod = (FIOMAN_SYS_FIOD *)p_tx_frame->fioman_context;
	/* Copy data from FIOD System buffers */
	FIOMSG_PAYLOAD( p_tx_frame )->frame_info[0] = p_sys_fiod->status_reset;

}

/*****************************************************************************/
/*****************************************************************************/
/*
This function is called when a frame 51 is to be TX'ed.
*/
/*****************************************************************************/

void
fioman_tx_frame_51
(
	FIOMSG_TX_FRAME		*p_tx_frame		/* Frame about to be sent */
)
{
	FIOMAN_SYS_FIOD		*p_sys_fiod;	/* For access to System info */
	int i, count;
	unsigned long flags;

	/* Copy input filter values */
	p_sys_fiod = (FIOMAN_SYS_FIOD *)p_tx_frame->fioman_context;
	spin_lock_irqsave(&p_sys_fiod->lock, flags);
	/* Copy data from FIOD System buffers */
	count = (p_tx_frame->len - 4) / 3;
	FIOMSG_PAYLOAD(p_tx_frame)->frame_info[0] = count;
	for(i=0;i<count;i++) {
		unsigned char input = i;
		if (!FIO_BIT_TEST(p_sys_fiod->input_transition_map, i))
			input |= 0x80;
		FIOMSG_PAYLOAD(p_tx_frame)->frame_info[(3*i)+1] = input;
		FIOMSG_PAYLOAD(p_tx_frame)->frame_info[(3*i)+2] = p_sys_fiod->input_filters_leading[i];
		FIOMSG_PAYLOAD(p_tx_frame)->frame_info[(3*i)+3] = p_sys_fiod->input_filters_trailing[i];
	}
	spin_unlock_irqrestore(&p_sys_fiod->lock, flags);
	pr_debug( "UPDATING Frame 51: %x %x %x %x %x %x %x %x %x %x %x %x %x %x %x %x\n",
		p_tx_frame->frame[3], p_tx_frame->frame[4], p_tx_frame->frame[5],
		p_tx_frame->frame[6], p_tx_frame->frame[7], p_tx_frame->frame[8],
		p_tx_frame->frame[9], p_tx_frame->frame[10], p_tx_frame->frame[11],
		p_tx_frame->frame[12], p_tx_frame->frame[13], p_tx_frame->frame[14],
		p_tx_frame->frame[15], p_tx_frame->frame[16], p_tx_frame->frame[17],
		p_tx_frame->frame[18] );
}

/*****************************************************************************/

/*****************************************************************************/
/*
This function is called when a frame 52 is to be TX'ed.
*/
/*****************************************************************************/

void
fioman_tx_frame_52
(
	FIOMSG_TX_FRAME		*p_tx_frame		/* Frame about to be sent */
)
{
}

/*****************************************************************************/


/*****************************************************************************/
/*
This function is called when a frame 53 is to be TX'ed.
*/
/*****************************************************************************/

void
fioman_tx_frame_53
(
	FIOMSG_TX_FRAME		*p_tx_frame		/* Frame about to be sent */
)
{
}

/*****************************************************************************/


/*****************************************************************************/
/*
This function is called when a frame 53 is to be TX'ed.
*/
/*****************************************************************************/

void
fioman_tx_frame_54
(
	FIOMSG_TX_FRAME		*p_tx_frame		/* Frame about to be sent */
)
{
  FIOMAN_SYS_FIOD		*p_sys_fiod;	/* For access to System info */
  /* Get access to system info */
	p_sys_fiod = (FIOMAN_SYS_FIOD *)p_tx_frame->fioman_context;
  FIOMSG_PAYLOAD(p_tx_frame)->frame_info[0] = p_sys_fiod->input_transition_block;
}

/*****************************************************************************/

/*****************************************************************************/
/*
This function is called when a frame 55 is to be TX'ed.
*/
/*****************************************************************************/

void
fioman_tx_frame_55
(
	FIOMSG_TX_FRAME		*p_tx_frame		/* Frame about to be sent */
)
{
	FIOMAN_SYS_FIOD		*p_sys_fiod;	/* For access to System info */
	int i, count;
	unsigned long	flags;

	/* copy output data and ctrl bitmaps to outgoing frame, translate mapping */

	/* Get access to system info */
	p_sys_fiod = (FIOMAN_SYS_FIOD *)p_tx_frame->fioman_context;

	spin_lock_irqsave(&p_sys_fiod->lock, flags);
	/* Copy data from FIOD System buffers */
	count = (p_tx_frame->len-3)/2;
	for(i=0;i<count;i++) {
		if (FIOMSG_PAYLOAD(p_tx_frame)->frame_info[i] != p_sys_fiod->outputs_plus[i]) {
			FIOMSG_PAYLOAD(p_tx_frame)->frame_info[i] = p_sys_fiod->outputs_plus[i];
		}
		if (FIOMSG_PAYLOAD(p_tx_frame)->frame_info[i+count] !=
				(p_sys_fiod->outputs_minus[i] ^ p_sys_fiod->outputs_plus[i])) {
			FIOMSG_PAYLOAD(p_tx_frame)->frame_info[i+count] =
				(p_sys_fiod->outputs_minus[i] ^ p_sys_fiod->outputs_plus[i]);
		}
	}

	/* For TS1 & TS2 set the Fault Monitor output */
	if (p_sys_fiod->fiod.fiod == FIOTS1 || p_sys_fiod->fiod.fiod == FIOTS2) {
		FIO_BIT_CLEAR(&FIOMSG_PAYLOAD(p_tx_frame)->frame_info[count], 78);
		if (p_sys_fiod->fm_state == FIO_TS_FM_OFF)
			FIO_BIT_SET(FIOMSG_PAYLOAD(p_tx_frame)->frame_info, 78);
		else
			FIO_BIT_CLEAR(FIOMSG_PAYLOAD(p_tx_frame)->frame_info, 78);
		/* For TS1 set the Volt Monitor output */
		if (p_sys_fiod->fiod.fiod == FIOTS1) {
			FIO_BIT_CLEAR(&FIOMSG_PAYLOAD(p_tx_frame)->frame_info[count], 79);
			if (p_sys_fiod->vm_state == FIO_TS1_VM_OFF)
				FIO_BIT_SET(FIOMSG_PAYLOAD(p_tx_frame)->frame_info, 79);
			else
				FIO_BIT_CLEAR(FIOMSG_PAYLOAD(p_tx_frame)->frame_info, 79);
		}
	}
#ifdef NEW_WATCHDOG
        if ((p_sys_fiod->watchdog_output >= 0)
                && (p_sys_fiod->watchdog_rate > FIO_HZ_ONCE) 
                && (p_tx_frame->cur_freq > FIO_HZ_ONCE)) {
                if (p_sys_fiod->watchdog_countdown == 0) {
                        /* toggle output */
                        p_sys_fiod->watchdog_state = !p_sys_fiod->watchdog_state;
                        /* refresh count */
                        p_sys_fiod->watchdog_countdown = 
                                fiomsg_get_hertz(p_tx_frame->cur_freq) / fiomsg_get_hertz(p_sys_fiod->watchdog_rate);
                }
                p_sys_fiod->watchdog_countdown--;
                FIO_BIT_CLEAR(&FIOMSG_PAYLOAD(p_tx_frame)->frame_info[count], p_sys_fiod->watchdog_output);
                if (p_sys_fiod->watchdog_state)
                        FIO_BIT_SET(FIOMSG_PAYLOAD(p_tx_frame)->frame_info, p_sys_fiod->watchdog_output);
                else
                        FIO_BIT_CLEAR(FIOMSG_PAYLOAD(p_tx_frame)->frame_info, p_sys_fiod->watchdog_output);
        }
#else
	/* Clear the trigger condition now that the watchdog output is sent */
	p_sys_fiod->watchdog_trigger_condition = false;
#endif
	spin_unlock_irqrestore(&p_sys_fiod->lock, flags);
	pr_debug( "UPDATING Frame 55: %x %x %x %x %x %x %x %x %x %x %x %x %x %x %x %x\n",
		p_tx_frame->frame[3], p_tx_frame->frame[4], p_tx_frame->frame[5],
		p_tx_frame->frame[6], p_tx_frame->frame[7], p_tx_frame->frame[8],
		p_tx_frame->frame[9], p_tx_frame->frame[10], p_tx_frame->frame[11],
		p_tx_frame->frame[12], p_tx_frame->frame[13], p_tx_frame->frame[14],
		p_tx_frame->frame[15], p_tx_frame->frame[16], p_tx_frame->frame[17],
		p_tx_frame->frame[18] );

}

/*****************************************************************************/


/*****************************************************************************/
/*
This function is called when a frame 61 is to be TX'ed.
*/
/*****************************************************************************/
void
fioman_tx_frame_61
(
	FIOMSG_TX_FRAME		*p_tx_frame		/* Frame about to be sent */
)
{
	struct list_head	*p_sys_elem;	/* Element from FIOMAN FIOD list */
	struct list_head	*p_next;		/* Temp for loop */
	FIOMAN_SYS_FIOD		*p_sys_fiod;	/* FIOD of destined frame */
	FIO_DEVICE_TYPE		fiod;
	int ii, output;
	unsigned long flags;

	/* Fill in payload with channel status */
	memset(FIOMSG_PAYLOAD(p_tx_frame)->frame_info, 0, (FIOMAN_FRAME_NO_61_SIZE-3));
	list_for_each_safe( p_sys_elem, p_next, &fioman_fiod_list )
	{
		/* Get a ptr to this list entry */
		p_sys_fiod = list_entry( p_sys_elem, FIOMAN_SYS_FIOD, elem );
		for (fiod=FIOOUT6SIU1;fiod<=FIOOUT14SIU2;fiod++) {
			if (p_sys_fiod->fiod.fiod == fiod) {
				/* Add channel states for this device */
				spin_lock_irqsave(&p_sys_fiod->lock, flags);
				for(ii=0; ii<FIO_CHANNELS; ii++) {
					if ( (output = p_sys_fiod->channel_map_green[ii]) > 0 ) {
						if (FIO_BIT_TEST(p_sys_fiod->outputs_plus, (output-1)))
							FIOMSG_PAYLOAD(p_tx_frame)->frame_info[8+ii/8] |= (0x1<<(ii%8));
					}
					if ( (output = p_sys_fiod->channel_map_yellow[ii]) > 0 ) {
						if (FIO_BIT_TEST(p_sys_fiod->outputs_plus, (output-1)))
							FIOMSG_PAYLOAD(p_tx_frame)->frame_info[4+ii/8] |= (0x1<<(ii%8));
					}
					if ( (output = p_sys_fiod->channel_map_red[ii]) > 0 ) {
						if (FIO_BIT_TEST(p_sys_fiod->outputs_plus, (output-1)))
							FIOMSG_PAYLOAD(p_tx_frame)->frame_info[ii/8] |= (0x1<<(ii%8));
					}
				}
				spin_unlock_irqrestore(&p_sys_fiod->lock, flags);
			}
		}
	}
	/* Add Dark Channel Map Selection */
	p_sys_fiod = (FIOMAN_SYS_FIOD *)p_tx_frame->fioman_context;
	spin_lock_irqsave(&p_sys_fiod->lock, flags);
	FIOMSG_PAYLOAD(p_tx_frame)->frame_info[12] = p_sys_fiod->cmu_mask;
	spin_unlock_irqrestore(&p_sys_fiod->lock, flags);
/*	printk( KERN_ALERT "UPDATING Frame 61: %x %x %x %x %x %x %x %x %x %x %x %x %x\n",
			p_tx_frame->frame[3], p_tx_frame->frame[4], p_tx_frame->frame[5],
			p_tx_frame->frame[6], p_tx_frame->frame[7], p_tx_frame->frame[8],
			p_tx_frame->frame[9], p_tx_frame->frame[10], p_tx_frame->frame[11],
			p_tx_frame->frame[12], p_tx_frame->frame[13], p_tx_frame->frame[14],
			p_tx_frame->frame[15] );*/

}


/*****************************************************************************/
/*
This function is called when a frame 62 is to be TX'ed.
*/
/*****************************************************************************/
void
fioman_tx_frame_62
(
	FIOMSG_TX_FRAME		*p_tx_frame		/* Frame about to be sent */
)
{
	FIOMAN_SYS_FIOD		*p_sys_fiod;	/* For access to System info */
	unsigned long	flags;
  unsigned char action = 0;

	/* Get access to system info */
	p_sys_fiod = (FIOMAN_SYS_FIOD *)p_tx_frame->fioman_context;

	spin_lock_irqsave(&p_sys_fiod->lock, flags);
	/* Copy data from FIOD System setting */
  if (p_sys_fiod->cmu_fsa == FIO_CMU_FSA_LATCHING) {
    action = 1;
  } else if (p_sys_fiod->cmu_fsa == FIO_CMU_FSA_NON_LATCHING) {
    action = 2;
  }
	FIOMSG_PAYLOAD(p_tx_frame)->frame_info[0] = action;
	spin_unlock_irqrestore(&p_sys_fiod->lock, flags);
}


/*****************************************************************************/
/*
This function is called when a frame 66 is to be TX'ed.
*/
/*****************************************************************************/
void
fioman_tx_frame_66
(
	FIOMSG_TX_FRAME		*p_tx_frame		/* Frame about to be sent */
)
{
  struct TIMESTRUCT ts;
	struct tm tm = {0};

	/* fill in payload with date/time */
  TIME_GET_TS(ts);
  TIME_TO_TM(ts, tm);
	FIOMSG_PAYLOAD( p_tx_frame )->frame_info[0] = tm.tm_mon+1;
	FIOMSG_PAYLOAD( p_tx_frame )->frame_info[1] = tm.tm_mday;
	FIOMSG_PAYLOAD( p_tx_frame )->frame_info[2] = tm.tm_year%100;
	FIOMSG_PAYLOAD( p_tx_frame )->frame_info[3] = tm.tm_hour;
	FIOMSG_PAYLOAD( p_tx_frame )->frame_info[4] = tm.tm_min;
	FIOMSG_PAYLOAD( p_tx_frame )->frame_info[5] = tm.tm_sec;
	FIOMSG_PAYLOAD( p_tx_frame )->frame_info[6] = TIME_GET_TENTHS(ts); /* tenths */
}


/*****************************************************************************/
/*
This function is called when a frame 67 is to be TX'ed.
*/
/*****************************************************************************/
void
fioman_tx_frame_67
(
	FIOMSG_TX_FRAME		*p_tx_frame		/* Frame about to be sent */
)
{
	struct list_head	*p_sys_elem;	/* Element from FIOMAN FIOD list */
	struct list_head	*p_next;		/* Temp for loop */
	FIOMAN_SYS_FIOD		*p_sys_fiod;	/* FIOD of destined frame */
	int ii, output;
	unsigned long flags;

	/* Fill in payload with channel status */
	memset(FIOMSG_PAYLOAD(p_tx_frame)->frame_info, 0, (FIOMAN_FRAME_NO_67_SIZE-3));
	list_for_each_safe( p_sys_elem, p_next, &fioman_fiod_list )
	{
		/* Get a ptr to this list entry */
		p_sys_fiod = list_entry( p_sys_elem, FIOMAN_SYS_FIOD, elem );
		if (IS_OUTSIU(p_sys_fiod->fiod.fiod)
			|| (p_sys_fiod->fiod.fiod == FIO332)) {
/*				pr_debug( "Frame 0: out+: %x %x %x\n",	p_sys_fiod->outputs_plus[0],
					p_sys_fiod->outputs_plus[1], p_sys_fiod->outputs_plus[2] );
				pr_debug( "Frame 0: out-: %x %x %x\n",	p_sys_fiod->outputs_minus[0],
					p_sys_fiod->outputs_minus[1], p_sys_fiod->outputs_minus[2] );
				pr_debug( "Frame 0: grn: %x %x %x %x %x %x %x %x %x %x %x %x %x %x %x %x\n",
					p_sys_fiod->channel_map_green[0], p_sys_fiod->channel_map_green[1],
					p_sys_fiod->channel_map_green[2], p_sys_fiod->channel_map_green[3],
					p_sys_fiod->channel_map_green[4], p_sys_fiod->channel_map_green[5],
					p_sys_fiod->channel_map_green[6], p_sys_fiod->channel_map_green[7],
					p_sys_fiod->channel_map_green[8], p_sys_fiod->channel_map_green[9],
					p_sys_fiod->channel_map_green[10], p_sys_fiod->channel_map_green[11],
					p_sys_fiod->channel_map_green[12], p_sys_fiod->channel_map_green[13],
					p_sys_fiod->channel_map_green[14], p_sys_fiod->channel_map_green[15]);
				pr_debug( "Frame 0: yel: %x %x %x %x %x %x %x %x %x %x %x %x %x %x %x %x\n",
					p_sys_fiod->channel_map_yellow[0], p_sys_fiod->channel_map_yellow[1],
					p_sys_fiod->channel_map_yellow[2], p_sys_fiod->channel_map_yellow[3],
					p_sys_fiod->channel_map_yellow[4], p_sys_fiod->channel_map_yellow[5],
					p_sys_fiod->channel_map_yellow[6], p_sys_fiod->channel_map_yellow[7],
					p_sys_fiod->channel_map_yellow[8], p_sys_fiod->channel_map_yellow[9],
					p_sys_fiod->channel_map_yellow[10], p_sys_fiod->channel_map_yellow[11],
					p_sys_fiod->channel_map_yellow[12], p_sys_fiod->channel_map_yellow[13],
					p_sys_fiod->channel_map_yellow[14], p_sys_fiod->channel_map_yellow[15]);
				pr_debug( "Frame 0: red: %x %x %x %x %x %x %x %x %x %x %x %x %x %x %x %x\n",
					p_sys_fiod->channel_map_red[0], p_sys_fiod->channel_map_red[1],
					p_sys_fiod->channel_map_red[2], p_sys_fiod->channel_map_red[3],
					p_sys_fiod->channel_map_red[4], p_sys_fiod->channel_map_red[5],
					p_sys_fiod->channel_map_red[6], p_sys_fiod->channel_map_red[7],
					p_sys_fiod->channel_map_red[8], p_sys_fiod->channel_map_red[9],
					p_sys_fiod->channel_map_red[10], p_sys_fiod->channel_map_red[11],
					p_sys_fiod->channel_map_red[12], p_sys_fiod->channel_map_red[13],
					p_sys_fiod->channel_map_red[14], p_sys_fiod->channel_map_red[15]);*/
				/* Add channel states for this device */
				spin_lock_irqsave(&p_sys_fiod->lock, flags);
				for(ii=0; ii<FIO_CHANNELS; ii++) {
					if ( (output = p_sys_fiod->channel_map_green[ii]) > 0 ) {
						if (FIO_BIT_TEST(p_sys_fiod->outputs_plus, (output-1)))
							FIOMSG_PAYLOAD(p_tx_frame)->frame_info[8+ii/8] |= (0x1<<(ii%8));
					}
					if ( (output = p_sys_fiod->channel_map_yellow[ii]) > 0 ) {
						if (FIO_BIT_TEST(p_sys_fiod->outputs_plus, (output-1)))
							FIOMSG_PAYLOAD(p_tx_frame)->frame_info[4+ii/8] |= (0x1<<(ii%8));
					}
					if ( (output = p_sys_fiod->channel_map_red[ii]) > 0 ) {
						if (FIO_BIT_TEST(p_sys_fiod->outputs_plus, (output-1)))
							FIOMSG_PAYLOAD(p_tx_frame)->frame_info[ii/8] |= (0x1<<(ii%8));
					}
				}
				spin_unlock_irqrestore(&p_sys_fiod->lock, flags);
		}
	}
	/* Add Dark Channel Map Selection */
	p_sys_fiod = (FIOMAN_SYS_FIOD *)p_tx_frame->fioman_context;
	spin_lock_irqsave(&p_sys_fiod->lock, flags);
	FIOMSG_PAYLOAD(p_tx_frame)->frame_info[12] = p_sys_fiod->cmu_mask;
	spin_unlock_irqrestore(&p_sys_fiod->lock, flags);
/*	printk( KERN_ALERT "UPDATING Frame 67: %x %x %x %x %x %x %x %x %x %x %x %x %x\n",
			p_tx_frame->frame[3], p_tx_frame->frame[4], p_tx_frame->frame[5],
			p_tx_frame->frame[6], p_tx_frame->frame[7], p_tx_frame->frame[8],
			p_tx_frame->frame[9], p_tx_frame->frame[10], p_tx_frame->frame[11],
			p_tx_frame->frame[12], p_tx_frame->frame[13], p_tx_frame->frame[14],
			p_tx_frame->frame[15] );*/

}



/*****************************************************************************/
/*
This function is called when a frame 81 is to be TX'ed.
*/
/*****************************************************************************/
void
fioman_tx_frame_81
(
	FIOMSG_TX_FRAME		*p_tx_frame		/* Frame about to be sent */
)
{
	struct list_head	*p_sys_elem;	/* Element from FIOMAN FIOD list */
	struct list_head	*p_next;		/* Temp for loop */
	FIOMAN_SYS_FIOD		*p_sys_fiod;	/* FIOD of destined frame */
	FIO_DEVICE_TYPE		fiod;
	int ii, output;
	unsigned long flags;

	/* Fill in payload with channel status */
	memset(FIOMSG_PAYLOAD(p_tx_frame)->frame_info, 0, (FIOMAN_FRAME_NO_81_SIZE-3));
	list_for_each_safe( p_sys_elem, p_next, &fioman_fiod_list )
	{
		/* Get a ptr to this list entry */
		p_sys_fiod = list_entry( p_sys_elem, FIOMAN_SYS_FIOD, elem );
		for (fiod=FIOOUT6SIU1;fiod<=FIOOUT14SIU2;fiod++) {
			if (p_sys_fiod->fiod.fiod == fiod) {
				/* Add channel states for this device */
				spin_lock_irqsave(&p_sys_fiod->lock, flags);
				for(ii=0; ii<FIO_CHANNELS; ii++) {
					if ( (output = p_sys_fiod->channel_map_green[ii]) > 0 ) {
						if (FIO_BIT_TEST(p_sys_fiod->outputs_plus, (output-1)))
							FIOMSG_PAYLOAD(p_tx_frame)->frame_info[8+ii/8] |= (0x1<<(ii%8));
					}
					if ( (output = p_sys_fiod->channel_map_yellow[ii]) > 0 ) {
						if (FIO_BIT_TEST(p_sys_fiod->outputs_plus, (output-1)))
							FIOMSG_PAYLOAD(p_tx_frame)->frame_info[4+ii/8] |= (0x1<<(ii%8));
					}
					if ( (output = p_sys_fiod->channel_map_red[ii]) > 0 ) {
						if (FIO_BIT_TEST(p_sys_fiod->outputs_plus, (output-1)))
							FIOMSG_PAYLOAD(p_tx_frame)->frame_info[ii/8] |= (0x1<<(ii%8));
					}
				}
				spin_unlock_irqrestore(&p_sys_fiod->lock, flags);
			}
		}
	}
	/* Add Dark Channel Map Selection */
	p_sys_fiod = (FIOMAN_SYS_FIOD *)p_tx_frame->fioman_context;
	spin_lock_irqsave(&p_sys_fiod->lock, flags);
	FIOMSG_PAYLOAD(p_tx_frame)->frame_info[12] = p_sys_fiod->cmu_mask;
	spin_unlock_irqrestore(&p_sys_fiod->lock, flags);
/*	printk( KERN_ALERT "UPDATING Frame 81: %x %x %x %x %x %x %x %x %x %x %x %x %x\n",
			p_tx_frame->frame[3], p_tx_frame->frame[4], p_tx_frame->frame[5],
			p_tx_frame->frame[6], p_tx_frame->frame[7], p_tx_frame->frame[8],
			p_tx_frame->frame[9], p_tx_frame->frame[10], p_tx_frame->frame[11],
			p_tx_frame->frame[12], p_tx_frame->frame[13], p_tx_frame->frame[14],
			p_tx_frame->frame[15] );*/

}

/*****************************************************************************/


/*****************************************************************************/
/*
This function is called when a frame 82 is to be TX'ed.
*/
/*****************************************************************************/
void
fioman_tx_frame_82
(
	FIOMSG_TX_FRAME		*p_tx_frame		/* Frame about to be sent */
)
{
	/*pr_debug( "UPDATING Frame 82\n" );*/
}

/*****************************************************************************/
/*****************************************************************************/
/*
This function is called when a frame 83 is to be TX'ed.
*/
/*****************************************************************************/
void
fioman_tx_frame_83
(
	FIOMSG_TX_FRAME		*p_tx_frame		/* Frame about to be sent */
)
{
	struct list_head	*p_sys_elem;	/* Element from FIOMAN FIOD list */
	struct list_head	*p_next;		/* Temp for loop */
	FIOMAN_SYS_FIOD		*p_sys_fiod;	/* FIOD of destined frame */
	FIO_DEVICE_TYPE		fiod;
	int ii, output;
	unsigned long flags;

	/* Fill in payload with channel status */
	memset(FIOMSG_PAYLOAD(p_tx_frame)->frame_info, 0, (FIOMAN_FRAME_NO_83_SIZE-3));
	list_for_each_safe( p_sys_elem, p_next, &fioman_fiod_list )
	{
		/* Get a ptr to this list entry */
		p_sys_fiod = list_entry( p_sys_elem, FIOMAN_SYS_FIOD, elem );
		for (fiod=FIOOUT6SIU1;fiod<=FIOOUT14SIU2;fiod++) {
			if (p_sys_fiod->fiod.fiod == fiod) {
				/* Add channel states for this device */
				spin_lock_irqsave(&p_sys_fiod->lock, flags);
				for(ii=0; ii<FIO_CHANNELS; ii++) {
					if ( (output = p_sys_fiod->channel_map_green[ii]) > 0 ) {
						if (FIO_BIT_TEST(p_sys_fiod->outputs_plus, (output-1)))
							FIOMSG_PAYLOAD(p_tx_frame)->frame_info[8+ii/8] |= (0x1<<(ii%8));
					}
					if ( (output = p_sys_fiod->channel_map_yellow[ii]) > 0 ) {
						if (FIO_BIT_TEST(p_sys_fiod->outputs_plus, (output-1)))
							FIOMSG_PAYLOAD(p_tx_frame)->frame_info[4+ii/8] |= (0x1<<(ii%8));
					}
					if ( (output = p_sys_fiod->channel_map_red[ii]) > 0 ) {
						if (FIO_BIT_TEST(p_sys_fiod->outputs_plus, (output-1)))
							FIOMSG_PAYLOAD(p_tx_frame)->frame_info[ii/8] |= (0x1<<(ii%8));
					}
				}
				spin_unlock_irqrestore(&p_sys_fiod->lock, flags);
			}
		}
	}
	/* Add Dark Channel Map Selection */
	p_sys_fiod = (FIOMAN_SYS_FIOD *)p_tx_frame->fioman_context;
	spin_lock_irqsave(&p_sys_fiod->lock, flags);
	FIOMSG_PAYLOAD(p_tx_frame)->frame_info[12] = p_sys_fiod->cmu_mask;
	spin_unlock_irqrestore(&p_sys_fiod->lock, flags);
/*	printk( KERN_ALERT "UPDATING Frame 83: %x %x %x %x %x %x %x %x %x %x %x %x %x\n",
			p_tx_frame->frame[3], p_tx_frame->frame[4], p_tx_frame->frame[5],
			p_tx_frame->frame[6], p_tx_frame->frame[7], p_tx_frame->frame[8],
			p_tx_frame->frame[9], p_tx_frame->frame[10], p_tx_frame->frame[11],
			p_tx_frame->frame[12], p_tx_frame->frame[13], p_tx_frame->frame[14],
			p_tx_frame->frame[15] );*/

}

/*****************************************************************************/

/*****************************************************************************/
/*
This function is called when a frame 9 is to be TX'ed.
*/
/*****************************************************************************/
void
fioman_tx_frame_9
(
	FIOMSG_TX_FRAME		*p_tx_frame		/* Frame about to be sent */
)
{
  struct TIMESTRUCT ts;
	struct tm tm = {0};
	struct list_head	*p_sys_elem;	/* Element from FIOMAN FIOD list */
	struct list_head	*p_next;		/* Temp for loop */
	FIOMAN_SYS_FIOD		*p_sys_fiod;	/* Device ptr */
	FIO_DEVICE_TYPE		fiod;

	/* fill in payload date/time fields */
  TIME_GET_TS(ts);
  TIME_TO_TM(ts, tm);
	FIOMSG_PAYLOAD( p_tx_frame )->frame_info[0] = tm.tm_mon+1;
	FIOMSG_PAYLOAD( p_tx_frame )->frame_info[1] = tm.tm_mday;
	FIOMSG_PAYLOAD( p_tx_frame )->frame_info[2] = tm.tm_year%100;
	FIOMSG_PAYLOAD( p_tx_frame )->frame_info[3] = tm.tm_hour;
	FIOMSG_PAYLOAD( p_tx_frame )->frame_info[4] = tm.tm_min;
	FIOMSG_PAYLOAD( p_tx_frame )->frame_info[5] = tm.tm_sec;
	FIOMSG_PAYLOAD( p_tx_frame )->frame_info[6] = TIME_GET_TENTHS(ts); /* tenths */
	/* fill in payload BIU presence map */
	FIOMSG_PAYLOAD( p_tx_frame )->frame_info[7] = 0;
	FIOMSG_PAYLOAD( p_tx_frame )->frame_info[8] = 0;
	list_for_each_safe( p_sys_elem, p_next, &fioman_fiod_list )
	{
		/* Get a ptr to this list entry */
		p_sys_fiod = list_entry( p_sys_elem, FIOMAN_SYS_FIOD, elem );
		for (fiod=FIOTF1;fiod<=FIOTF8;fiod++) {
			if (p_sys_fiod->fiod.fiod == fiod)
				FIOMSG_PAYLOAD(p_tx_frame)->frame_info[7] |= (1<<(fiod-FIOTF1));
		}
		for (fiod=FIODR1;fiod<=FIODR8;fiod++) {
			if (p_sys_fiod->fiod.fiod == fiod)
				FIOMSG_PAYLOAD(p_tx_frame)->frame_info[8] |= (1<<(fiod-FIODR1));
		}
	}

}

/*****************************************************************************/


/*****************************************************************************/
/*
This function is called when a frame 0 is to be TX'ed.
*/
/*****************************************************************************/
void
fioman_tx_frame_0
(
	FIOMSG_TX_FRAME		*p_tx_frame		/* Frame about to be sent */
)
{
	struct list_head	*p_sys_elem;	/* Element from FIOMAN FIOD list */
	struct list_head	*p_next;		/* Temp for loop */
	FIOMAN_SYS_FIOD		*p_sys_fiod;	/* FIOD of destined frame */
	//FIO_DEVICE_TYPE		fiod;
	int ii, output;
	unsigned long flags;

	/* Fill in payload with channel status */
	memset(FIOMSG_PAYLOAD(p_tx_frame)->frame_info, 0, (FIOMAN_FRAME_NO_0_SIZE-3));
	list_for_each_safe( p_sys_elem, p_next, &fioman_fiod_list )
	{
		/* Get a ptr to this list entry */
		p_sys_fiod = list_entry( p_sys_elem, FIOMAN_SYS_FIOD, elem );
		if (IS_TFBIU(p_sys_fiod->fiod.fiod)
			|| (p_sys_fiod->fiod.fiod == FIOTS1)
			|| (p_sys_fiod->fiod.fiod == FIO332)
                        || IS_OUTSIU(p_sys_fiod->fiod.fiod)) {
/*				pr_debug("Frame 0: out+: %x %x %x\n",	p_sys_fiod->outputs_plus[0],
					p_sys_fiod->outputs_plus[1], p_sys_fiod->outputs_plus[2] );
				pr_debug("Frame 0: out-: %x %x %x\n",	p_sys_fiod->outputs_minus[0],
					p_sys_fiod->outputs_minus[1], p_sys_fiod->outputs_minus[2] );
				pr_debug("Frame 0: grn: %x %x %x %x %x %x %x %x %x %x %x %x %x %x %x %x\n",
					p_sys_fiod->channel_map_green[0], p_sys_fiod->channel_map_green[1],
					p_sys_fiod->channel_map_green[2], p_sys_fiod->channel_map_green[3],
					p_sys_fiod->channel_map_green[4], p_sys_fiod->channel_map_green[5],
					p_sys_fiod->channel_map_green[6], p_sys_fiod->channel_map_green[7],
					p_sys_fiod->channel_map_green[8], p_sys_fiod->channel_map_green[9],
					p_sys_fiod->channel_map_green[10], p_sys_fiod->channel_map_green[11],
					p_sys_fiod->channel_map_green[12], p_sys_fiod->channel_map_green[13],
					p_sys_fiod->channel_map_green[14], p_sys_fiod->channel_map_green[15]);
				pr_debug("Frame 0: yel: %x %x %x %x %x %x %x %x %x %x %x %x %x %x %x %x\n",
					p_sys_fiod->channel_map_yellow[0], p_sys_fiod->channel_map_yellow[1],
					p_sys_fiod->channel_map_yellow[2], p_sys_fiod->channel_map_yellow[3],
					p_sys_fiod->channel_map_yellow[4], p_sys_fiod->channel_map_yellow[5],
					p_sys_fiod->channel_map_yellow[6], p_sys_fiod->channel_map_yellow[7],
					p_sys_fiod->channel_map_yellow[8], p_sys_fiod->channel_map_yellow[9],
					p_sys_fiod->channel_map_yellow[10], p_sys_fiod->channel_map_yellow[11],
					p_sys_fiod->channel_map_yellow[12], p_sys_fiod->channel_map_yellow[13],
					p_sys_fiod->channel_map_yellow[14], p_sys_fiod->channel_map_yellow[15]);
				pr_debug("Frame 0: red: %x %x %x %x %x %x %x %x %x %x %x %x %x %x %x %x\n",
					p_sys_fiod->channel_map_red[0], p_sys_fiod->channel_map_red[1],
					p_sys_fiod->channel_map_red[2], p_sys_fiod->channel_map_red[3],
					p_sys_fiod->channel_map_red[4], p_sys_fiod->channel_map_red[5],
					p_sys_fiod->channel_map_red[6], p_sys_fiod->channel_map_red[7],
					p_sys_fiod->channel_map_red[8], p_sys_fiod->channel_map_red[9],
					p_sys_fiod->channel_map_red[10], p_sys_fiod->channel_map_red[11],
					p_sys_fiod->channel_map_red[12], p_sys_fiod->channel_map_red[13],
					p_sys_fiod->channel_map_red[14], p_sys_fiod->channel_map_red[15]);*/
			/* Add channel states for this device */
			spin_lock_irqsave(&p_sys_fiod->lock, flags);
			for(ii=0; ii<FIO_CHANNELS; ii++) {
				if ( (output = p_sys_fiod->channel_map_green[ii]) > 0 ) {
					if (FIO_BIT_TEST(p_sys_fiod->outputs_plus, (output-1)))
						FIOMSG_PAYLOAD(p_tx_frame)->frame_info[ii/4] |= (0x1<<(2*(ii%4)));
					if (FIO_BIT_TEST(p_sys_fiod->outputs_minus, (output-1)))
						FIOMSG_PAYLOAD(p_tx_frame)->frame_info[ii/4] |= (0x2<<(2*(ii%4)));
				}
				if ( (output = p_sys_fiod->channel_map_yellow[ii]) > 0 ) {
					if (FIO_BIT_TEST(p_sys_fiod->outputs_plus, (output-1)))
						FIOMSG_PAYLOAD(p_tx_frame)->frame_info[4+ii/4] |= (0x1<<(2*(ii%4)));
					if (FIO_BIT_TEST(p_sys_fiod->outputs_minus, (output-1)))
						FIOMSG_PAYLOAD(p_tx_frame)->frame_info[4+ii/4] |= (0x2<<(2*(ii%4)));
				}
				if ( (output = p_sys_fiod->channel_map_red[ii]) > 0 ) {
					if (FIO_BIT_TEST(p_sys_fiod->outputs_plus, (output-1)))
						FIOMSG_PAYLOAD(p_tx_frame)->frame_info[8+ii/4] |= (0x1<<(2*(ii%4)));
					if (FIO_BIT_TEST(p_sys_fiod->outputs_minus, (output-1)))
						FIOMSG_PAYLOAD(p_tx_frame)->frame_info[8+ii/4] |= (0x2<<(2*(ii%4)));
				}
			}
			spin_unlock_irqrestore(&p_sys_fiod->lock, flags);
		}
	}
	p_sys_fiod = (FIOMAN_SYS_FIOD *)p_tx_frame->fioman_context;
	spin_lock_irqsave(&p_sys_fiod->lock, flags);
	FIOMSG_PAYLOAD(p_tx_frame)->frame_info[12] =
			(p_sys_fiod->flash_bit == FIO_MMU_FLASH_BIT_ON)?0x80:0x0;
	spin_unlock_irqrestore(&p_sys_fiod->lock, flags);
	/*pr_debug("UPDATING Frame 0: %x %x %x %x %x %x %x %x %x %x %x %x %x\n",
			p_tx_frame->frame[3], p_tx_frame->frame[4], p_tx_frame->frame[5],
			p_tx_frame->frame[6], p_tx_frame->frame[7], p_tx_frame->frame[8],
			p_tx_frame->frame[9], p_tx_frame->frame[10], p_tx_frame->frame[11],
			p_tx_frame->frame[12], p_tx_frame->frame[13], p_tx_frame->frame[14],
			p_tx_frame->frame[15] );*/
}

/*****************************************************************************/

/*****************************************************************************/
/*
This function is called when a frame 10/11 is to be TX'ed.
*/
/*****************************************************************************/
void
fioman_tx_frame_10_11
(
	FIOMSG_TX_FRAME		*p_tx_frame		/* Frame about to be sent */
)
{
	FIOMAN_SYS_FIOD		*p_sys_fiod;	/* For access to System info */
	int i;
	u8 src_mask, dst_mask;
	unsigned long flags;

/* copy output bitmaps to outgoing frame */

	/* Get access to system info */
	p_sys_fiod = (FIOMAN_SYS_FIOD *)p_tx_frame->fioman_context;

	/* Copy data from FIOD System buffers */
	spin_lock_irqsave(&p_sys_fiod->lock, flags);
	for(i=0;i<24;i++) {
		src_mask = 1<<(i%8);
		dst_mask = 1<<((i%4)*2);
		if (p_sys_fiod->outputs_plus[i/8] & src_mask)
			FIOMSG_PAYLOAD(p_tx_frame)->frame_info[i/4] |= dst_mask;
		else
			FIOMSG_PAYLOAD(p_tx_frame)->frame_info[i/4] &= ~dst_mask;

		if (p_sys_fiod->outputs_minus[i/8] & src_mask)
			FIOMSG_PAYLOAD(p_tx_frame)->frame_info[i/4] |= dst_mask<<1;
		else
			FIOMSG_PAYLOAD(p_tx_frame)->frame_info[i/4] &= ~(dst_mask<<1);
	}
	for(i=0;i<2;i++) {
		FIOMSG_PAYLOAD(p_tx_frame)->frame_info[6 + i] =
			p_sys_fiod->outputs_plus[3 + i] | p_sys_fiod->outputs_minus[3 + i];
	}

#ifdef NEW_WATCHDOG
  /* Handle watchdog output pin for this module */
  if ((p_sys_fiod->watchdog_output >= 0)
    && (p_sys_fiod->watchdog_rate > FIO_HZ_ONCE)
    && (p_tx_frame->cur_freq > FIO_HZ_ONCE)) {
    if (p_sys_fiod->watchdog_countdown == 0) {
      /* toggle output */
      p_sys_fiod->watchdog_state = !p_sys_fiod->watchdog_state;
      /* refresh count */
      p_sys_fiod->watchdog_countdown =
        fiomsg_get_hertz(p_tx_frame->cur_freq) / fiomsg_get_hertz(p_sys_fiod->watchdog_rate);
    }
    p_sys_fiod->watchdog_countdown--;
    if (p_sys_fiod->watchdog_output < 24) {
      if (p_sys_fiod->watchdog_state) {
        FIOMSG_PAYLOAD(p_tx_frame)->frame_info[p_sys_fiod->watchdog_output/4] |= 1 << ((p_sys_fiod->watchdog_output%4)*2);
        FIOMSG_PAYLOAD(p_tx_frame)->frame_info[p_sys_fiod->watchdog_output/4] |= 1 << (((p_sys_fiod->watchdog_output%4)*2)+1);
      } else {
        FIOMSG_PAYLOAD(p_tx_frame)->frame_info[p_sys_fiod->watchdog_output/4] &= ~(1 << ((p_sys_fiod->watchdog_output%4)*2));
        FIOMSG_PAYLOAD(p_tx_frame)->frame_info[p_sys_fiod->watchdog_output/4] &= ~(1 << (((p_sys_fiod->watchdog_output%4)*2)+1));
      }
    } else {
      if (p_sys_fiod->watchdog_state)
        FIOMSG_PAYLOAD(p_tx_frame)->frame_info[3 + (p_sys_fiod->watchdog_output/8)] |= 1 << (p_sys_fiod->watchdog_output%8);
      else
        FIOMSG_PAYLOAD(p_tx_frame)->frame_info[3 + (p_sys_fiod->watchdog_output/8)] &= ~(1 << (p_sys_fiod->watchdog_output%8));
    }
  }
#else
	/* Clear the trigger condition now that the watchdog output is sent */
	p_sys_fiod->watchdog_trigger_condition = false;
#endif

	/*if ((p_sys_fiod->outputs_plus[0]|p_sys_fiod->outputs_plus[1]|p_sys_fiod->outputs_plus[2]) != 0xff)
		pr_debug( "UPDATING Frame 10/11: %x %x %x %x %x %x\n",
			p_tx_frame->frame[3], p_tx_frame->frame[4], p_tx_frame->frame[5],
			p_tx_frame->frame[6], p_tx_frame->frame[7], p_tx_frame->frame[8] );*/
	spin_unlock_irqrestore(&p_sys_fiod->lock, flags);

}

/*****************************************************************************/
/*****************************************************************************/
/*
This function is called when a frame 12/13 is to be TX'ed.
*/
/*****************************************************************************/
void
fioman_tx_frame_12_13
(
	FIOMSG_TX_FRAME		*p_tx_frame		/* Frame about to be sent */
)
{
	FIOMAN_SYS_FIOD		*p_sys_fiod;	/* For access to System info */
	int i;
	unsigned long flags;

/* copy output bitmaps to outgoing frame */

	/* Get access to system info */
	p_sys_fiod = (FIOMAN_SYS_FIOD *)p_tx_frame->fioman_context;

	/* Copy data from FIOD System buffers */
	spin_lock_irqsave(&p_sys_fiod->lock, flags);
	for(i=0;i<5;i++) {
		FIOMSG_PAYLOAD(p_tx_frame)->frame_info[i] =
			p_sys_fiod->outputs_plus[i] | p_sys_fiod->outputs_minus[i];
	}

#ifdef NEW_WATCHDOG
  /* Handle watchdog output pin for this module */
  if ((p_sys_fiod->watchdog_output >= 0)
    && (p_sys_fiod->watchdog_rate > FIO_HZ_ONCE)
    && (p_tx_frame->cur_freq > FIO_HZ_ONCE)) {
    if (p_sys_fiod->watchdog_countdown == 0) {
      /* toggle output */
      p_sys_fiod->watchdog_state = !p_sys_fiod->watchdog_state;
      /* refresh count */
      p_sys_fiod->watchdog_countdown =
        fiomsg_get_hertz(p_tx_frame->cur_freq) / fiomsg_get_hertz(p_sys_fiod->watchdog_rate);
    }
    p_sys_fiod->watchdog_countdown--;
    if (p_sys_fiod->watchdog_state)
      FIOMSG_PAYLOAD(p_tx_frame)->frame_info[p_sys_fiod->watchdog_output/8]
        |= (1 << (p_sys_fiod->watchdog_output%8));
    else
      FIOMSG_PAYLOAD(p_tx_frame)->frame_info[p_sys_fiod->watchdog_output/8]
        &= ~(1 << (p_sys_fiod->watchdog_output%8));
  }
#else
	/* Clear the trigger condition now that the watchdog output is sent */
	p_sys_fiod->watchdog_trigger_condition = false;
#endif

	spin_unlock_irqrestore(&p_sys_fiod->lock, flags);
	/*pr_debug("UPDATING Frame 10/11: %x %x %x %x %x %x\n",
			p_tx_frame->frame[3], p_tx_frame->frame[4], p_tx_frame->frame[5],
			p_tx_frame->frame[6], p_tx_frame->frame[7], p_tx_frame->frame[8] );*/

}

/*****************************************************************************/

/*****************************************************************************/
/*
 * Common initialization for FIOMSG_RX_FRAME type
 */
void fioman_rx_frame_init(FIOMAN_SYS_FIOD *p_sys_fiod, FIOMSG_RX_FRAME *p_rx_frame)
{
	INIT_LIST_HEAD( &p_rx_frame->elem );
	p_rx_frame->rx_func = NULL;
	memset(&p_rx_frame->info, 0, sizeof(FIO_FRAME_INFO));
	p_rx_frame->info.frequency = FIO_HZ_10;
	p_rx_frame->resp = false;
	p_rx_frame->fioman_context = (void *)p_sys_fiod;
	p_rx_frame->fiod = p_sys_fiod->fiod.fiod;
	p_rx_frame->notify_async_queue = NULL;
}


/*****************************************************************************/
/*
This function is used to ready a generic response frame to be placed into the
response frame list for this fiod for this port.
*/
/*****************************************************************************/

void *
fioman_ready_generic_rx_frame
(
	FIOMAN_SYS_FIOD	*p_sys_fiod,		/* FIOD of destined frame */
	u8 frame_no
)
{
	FIOMSG_RX_FRAME	*p_rx;		/* Ptr of frame buffer */

	/* kalloc the actual frame for this port */
	/* -1 is for the one byte of frame payload defined in FIOMSG_RX_FRAME */
	if ( ( p_rx = (FIOMSG_RX_FRAME *)kzalloc( sizeof( FIOMSG_RX_FRAME ) - 1
		+ FIOMAN_MAX_RX_FRAME_SIZE, GFP_KERNEL ) ) )
	{
		/* kmalloc succeeded, therefore init buffer */
		fioman_rx_frame_init(p_sys_fiod, p_rx);
		FIOMSG_PAYLOAD( p_rx )->frame_no = frame_no;
		p_rx->len = FIOMAN_MAX_RX_FRAME_SIZE;
	}
	else
	{
		/* Could not kalloc */
		return ( ERR_PTR( -ENOMEM ) );
	}

	/* Return what we prepared */
	return ( (void *)p_rx );
}

/*****************************************************************************/


/*****************************************************************************/
/*
This function is called when a frame 129 is RX'ed.
*/
/*****************************************************************************/

void
fioman_rx_frame_129
(
	FIOMSG_RX_FRAME		*p_rx_frame		/* Frame received */
)
{
	/*FIOMAN_SYS_FIOD		*p_sys_fiod;*/	/* For access to System info */

	/* Get access to system info */
	/*p_sys_fiod = (FIOMAN_SYS_FIOD *)p_rx_frame->fioman_context;*/

/*pr_debug( "UPDATING Frame 129\n" );*/
}

/*****************************************************************************/
/*****************************************************************************/
/*
This function is called when a frame 131 is RX'ed.
*/
/*****************************************************************************/

void
fioman_rx_frame_131
(
	FIOMSG_RX_FRAME		*p_rx_frame		/* Frame received */
)
{
	/*FIOMAN_SYS_FIOD		*p_sys_fiod;*/	/* For access to System info */

	/* Get access to system info */
	/*p_sys_fiod = (FIOMAN_SYS_FIOD *)p_rx_frame->fioman_context;*/

/*pr_debug( "UPDATING Frame 131\n" );*/
}

/*****************************************************************************/
/*****************************************************************************/
/*
This function is called when a frame 138/139/140/141 is RX'ed.
*/
/*****************************************************************************/

void
fioman_rx_frame_138_141
(
	FIOMSG_RX_FRAME		*p_rx_frame		/* Frame received */
)
{
	FIOMAN_SYS_FIOD		*p_sys_fiod;	/* For access to System info */
	int i;
	unsigned long flags;

	/* Get access to system info */
	p_sys_fiod = (FIOMAN_SYS_FIOD *)p_rx_frame->fioman_context;

/*pr_debug( "UPDATING Frame 138/139/140/141\n" );*/

	/* Save data into FIOD System buffers */
	spin_lock_irqsave(&p_sys_fiod->lock, flags);
	for(i=0;i<p_rx_frame->len-3;i++) {
		p_sys_fiod->inputs_raw[i] = FIOMSG_PAYLOAD(p_rx_frame)->frame_info[i];
	}
	spin_unlock_irqrestore(&p_sys_fiod->lock, flags);

		/*pr_debug("UPDATING Frame 138/141: %x %x %x %x %x\n",
				FIOMSG_PAYLOAD(p_rx_frame)->frame_info[0],
				FIOMSG_PAYLOAD(p_rx_frame)->frame_info[1],
				FIOMSG_PAYLOAD(p_rx_frame)->frame_info[2],
				FIOMSG_PAYLOAD(p_rx_frame)->frame_info[3],
				FIOMSG_PAYLOAD(p_rx_frame)->frame_info[4]);*/
/*  */
/* Set BIT 100 for testing */
/*(void)memset( p_sys_fiod->inputs_raw, 0, sizeof( p_sys_fiod->inputs_raw ) );
FIO_BIT_SET( p_sys_fiod->inputs_raw, 100 );*/

}

/*****************************************************************************/
/*****************************************************************************/
/*
This function is called when a frame 148/151 is RX'ed.
*/
/*****************************************************************************/

void fioman_rx_frame_148_151(FIOMSG_RX_FRAME *p_rx_frame /* Frame received */
) {
  FIOMAN_SYS_FIOD *p_sys_fiod; /* For access to System info */
  FIOMAN_APP_FIOD *p_app_fiod; /* Ptr to app fiod structure */
  FIO_TRANS_BUFFER entry;
  struct list_head *p_app_elem; /* Ptr to app element being examined */
  int i;
  unsigned long flags;
  uint8_t inputs[2] = {0}, trans[2] = {0};

  /* Get access to system info */
  p_sys_fiod = (FIOMAN_SYS_FIOD *)p_rx_frame->fioman_context;

  /* Save data into FIOD System buffers */
  spin_lock_irqsave(&p_sys_fiod->lock, flags);
  for (i = 0; i < 2; i++) {
    inputs[i] = p_sys_fiod->inputs_raw[i] =
        FIOMSG_PAYLOAD(p_rx_frame)->frame_info[i + 32];
    trans[i] = FIOMSG_PAYLOAD(p_rx_frame)->frame_info[i + 34];
  }
  // Add transitions based on timestamps
  for (i = 0; i < 16; i++) {
    if (trans[i / 8] & (1 << (i % 8))) {
      /* Update each app transition fifo */
      entry.input_point = i;
      entry.state = (inputs[i / 8] & (1 << (i % 8))) ? 1 : 0;
      entry.timestamp = FIOMSG_PAYLOAD(p_rx_frame)->frame_info[i * 2];
      entry.timestamp |= FIOMSG_PAYLOAD(p_rx_frame)->frame_info[(i * 2) + 1]
                         << 8;
      // push entry to each app_fiod fifo
      list_for_each(p_app_elem, &p_sys_fiod->app_fiod_list) {
        /* Get a ptr to this list entry */
        p_app_fiod = list_entry(p_app_elem, FIOMAN_APP_FIOD, sys_elem);
        if ((p_app_fiod->transition_status != FIO_TRANS_APP_OVERRUN) &&
            ((entry.input_point == 0x7f) /* rollover entry */
             || FIO_BIT_TEST(p_app_fiod->input_transition_map,
                             entry.input_point))) {
          if (FIOMAN_FIFO_AVAIL(p_app_fiod->transition_fifo) <
              sizeof(FIO_TRANS_BUFFER)) {
            // app fifo status is overflow
            if (p_app_fiod->transition_status == FIO_TRANS_SUCCESS)
              p_app_fiod->transition_status = FIO_TRANS_APP_OVERRUN;
          } else {
            FIOMAN_FIFO_PUT(p_app_fiod->transition_fifo, &entry,
                            sizeof(FIO_TRANS_BUFFER));
            pr_debug("fioman_rx_frame_148/151:transition:ip=%d state=%d "
                     "time=%d:fifo@%p=%d, st=%d\n",
                     entry.input_point, entry.state, entry.timestamp,
                     &p_app_fiod->transition_fifo,
                     kfifo_len(&p_app_fiod->transition_fifo),
                     p_app_fiod->transition_status);
          }
        }
      }
      p_sys_fiod->input_transition_block++;
    }
  }
  spin_unlock_irqrestore(&p_sys_fiod->lock, flags);
  
  /*pr_debug("UPDATING Frame 148/151: %x %x\n",
          p_sys_fiod->inputs_raw[0], p_sys_fiod->inputs_raw[1] );*/
  
}

/*****************************************************************************/
/*****************************************************************************/
/*
This function is called when a frame 177 is RX'ed.
*/
/*****************************************************************************/

void
fioman_rx_frame_177
(
	FIOMSG_RX_FRAME		*p_rx_frame		/* Frame received */
)
{
	FIOMAN_SYS_FIOD		*p_sys_fiod;	/* For access to System info */
	unsigned long flags;

	/* Get access to system info */
	p_sys_fiod = (FIOMAN_SYS_FIOD *)p_rx_frame->fioman_context;


/*pr_debug( "UPDATING Frame 177\n" );*/


	/* Save data into FIOD System buffers */
	spin_lock_irqsave(&p_sys_fiod->lock, flags);
	p_sys_fiod->status = FIOMSG_PAYLOAD(p_rx_frame)->frame_info[0]; /* status bits */
	/* rx err count */
	/* tx err count */
	/* timestamp */

	/* reset status error flags */
pr_debug("fioman_rx_frame_177: status=%x\n", p_sys_fiod->status);
	if (p_sys_fiod->status & 0xc1) {/* P, E or W bits */
		p_sys_fiod->status_reset = p_sys_fiod->status & 0xc1;
		/* schedule frame 51 to reconfigure input point filters */
    	/* and reconfigure input transition monitoring */
    	p_sys_fiod->inputs_configured = false;
    	fiomsg_tx_add_frame(
			FIOMSG_P_PORT(p_sys_fiod->fiod.port),
			fioman_ready_tx_frame(p_sys_fiod, FIOMAN_FRAME_NO_51, &frame_51_init));
    	fiomsg_rx_add_frame(
			FIOMSG_P_PORT(p_sys_fiod->fiod.port),
			fioman_ready_rx_frame(p_sys_fiod, FIOMAN_FRAME_NO_179, &frame_179_init));
	} else
		p_sys_fiod->status_reset = 0;

	spin_unlock_irqrestore(&p_sys_fiod->lock, flags);
}

/*****************************************************************************/
/*****************************************************************************/
/*
This function is called when a frame 179 is RX'ed.
*/
/*****************************************************************************/

void
fioman_rx_frame_179
(
	FIOMSG_RX_FRAME		*p_rx_frame		/* Frame received */
)
{
	FIOMAN_SYS_FIOD *p_sys_fiod;	/* For access to System info */
	unsigned char status;
	unsigned long flags;

	/* Get access to system info */
	p_sys_fiod = (FIOMAN_SYS_FIOD *)p_rx_frame->fioman_context;


/*pr_debug( "UPDATING Frame 179\n" );*/

	status = FIOMSG_PAYLOAD(p_rx_frame)->frame_info[0]; /* status bits */
	/* If status indicates error, maybe reset all filters to default? */
  if (status == 0) {
    spin_lock_irqsave(&p_sys_fiod->lock, flags);
    p_sys_fiod->inputs_configured = true;
    /* Remove frame 51 from schedule */
    fioman_remove_frame(p_sys_fiod, FIOMAN_FRAME_NO_51);
    spin_unlock_irqrestore(&p_sys_fiod->lock, flags);
  }
    
	pr_debug("fioman_rx_frame_179: status=%x\n", status);

}

/*****************************************************************************/
/*****************************************************************************/
/*
This function is called when a frame 180 is RX'ed.
*/
/*****************************************************************************/

void
fioman_rx_frame_180
(
	FIOMSG_RX_FRAME		*p_rx_frame		/* Frame received */
)
{
	FIOMAN_SYS_FIOD		*p_sys_fiod;	/* For access to System info */
	int i;
	unsigned long flags;
	
	/* Get access to system info */
	p_sys_fiod = (FIOMAN_SYS_FIOD *)p_rx_frame->fioman_context;

	pr_debug("fioman_rx_frame_180: reading %d input bytes\n",p_rx_frame->len-7);

	/* Save data into FIOD System buffers */
	spin_lock_irqsave(&p_sys_fiod->lock, flags);
	for(i=0;i<p_rx_frame->len-7;i++) {
		p_sys_fiod->inputs_raw[i] = FIOMSG_PAYLOAD(p_rx_frame)->frame_info[i];
	}
	spin_unlock_irqrestore(&p_sys_fiod->lock, flags);

}

/*****************************************************************************/

/*****************************************************************************/
/*
This function is called when a frame 181 is RX'ed.
*/
/*****************************************************************************/

void
fioman_rx_frame_181
(
	FIOMSG_RX_FRAME		*p_rx_frame		/* Frame received */
)
{
	FIOMAN_SYS_FIOD		*p_sys_fiod;	/* For access to System info */
	int i;
	unsigned long flags;

	/* Get access to system info */
	p_sys_fiod = (FIOMAN_SYS_FIOD *)p_rx_frame->fioman_context;

/*pr_debug( "UPDATING Frame 181\n" );*/

	/* Save data into FIOD System buffers */
	spin_lock_irqsave(&p_sys_fiod->lock, flags);
	for(i=0;i<p_rx_frame->len-7;i++) {
		p_sys_fiod->inputs_filtered[i] = FIOMSG_PAYLOAD(p_rx_frame)->frame_info[i];
	}
	spin_unlock_irqrestore(&p_sys_fiod->lock, flags);

}

/*****************************************************************************/

/*****************************************************************************/
/*
This function is called when a frame 182 is RX'ed.
*/
/*****************************************************************************/

void
fioman_rx_frame_182
(
	FIOMSG_RX_FRAME		*p_rx_frame		/* Frame received */
)
{
	FIOMAN_SYS_FIOD		*p_sys_fiod;	/* For access to System info */
	FIOMAN_APP_FIOD		*p_app_fiod;	/* Ptr to app fiod structure */
	int i;
	unsigned long flags;
        unsigned char block, count;
	FIO_TRANS_BUFFER entry;
	struct list_head *p_app_elem;           /* Ptr to app element being examined */

	/* Get access to system info */
	p_sys_fiod = (FIOMAN_SYS_FIOD *)p_rx_frame->fioman_context;

        /* Update transition buffers */
        spin_lock_irqsave(&p_sys_fiod->lock, flags);
        /* Check block number */
        block = FIOMSG_PAYLOAD(p_rx_frame)->frame_info[0];
        /* Get number of entries in this frame */
        count = FIOMSG_PAYLOAD(p_rx_frame)->frame_info[1];
        /* Check status byte */
        if( FIOMSG_PAYLOAD(p_rx_frame)->frame_info[2+(count*3)] & 0xc ) {
                // Overflow condition
                list_for_each( p_app_elem, &p_sys_fiod->app_fiod_list ) {
                        /* Get a ptr to this list entry */
                        p_app_fiod = list_entry( p_app_elem, FIOMAN_APP_FIOD, sys_elem );
                        if (p_app_fiod->input_transition_map != 0)
                                p_app_fiod->transition_status = FIO_TRANS_FIOD_OVERRUN;
                }
        }
        /* Update each app transition fifo */
        for(i=0;i<count;i++) {
		entry.input_point = FIOMSG_PAYLOAD(p_rx_frame)->frame_info[2+(i*3)]&0x7f;
		entry.state = (FIOMSG_PAYLOAD(p_rx_frame)->frame_info[2+(i*3)]&0x80)?1:0;
		entry.timestamp = FIOMSG_PAYLOAD(p_rx_frame)->frame_info[2+(i*3)+2];
		entry.timestamp |= FIOMSG_PAYLOAD(p_rx_frame)->frame_info[2+(i*3)+1]<<8;
		// push entry to each app_fiod fifo
                list_for_each( p_app_elem, &p_sys_fiod->app_fiod_list ) {
                        /* Get a ptr to this list entry */
                        p_app_fiod = list_entry( p_app_elem, FIOMAN_APP_FIOD, sys_elem );
                        if ((p_app_fiod->transition_status != FIO_TRANS_APP_OVERRUN)
                                && ((entry.input_point == 0x7f) /* rollover entry */
                                || FIO_BIT_TEST(p_app_fiod->input_transition_map, entry.input_point))) {
                                if (FIOMAN_FIFO_AVAIL(p_app_fiod->transition_fifo) < sizeof(FIO_TRANS_BUFFER)) {
                                        // app fifo status is overflow
                                        if (p_app_fiod->transition_status == FIO_TRANS_SUCCESS)
                                                p_app_fiod->transition_status = FIO_TRANS_APP_OVERRUN;
                                } else {
                                        FIOMAN_FIFO_PUT(p_app_fiod->transition_fifo, &entry, sizeof(FIO_TRANS_BUFFER));
                                        pr_debug("fioman_rx_frame_182:transition:ip=%d state=%d time=%d:fifo@%p=%d, st=%d\n",
                                                entry.input_point, entry.state, entry.timestamp, &p_app_fiod->transition_fifo,
                                                kfifo_len(&p_app_fiod->transition_fifo), p_app_fiod->transition_status);
                                }
                        }
                }
        }
  p_sys_fiod->input_transition_block++;
	spin_unlock_irqrestore(&p_sys_fiod->lock, flags);

pr_debug( "UPDATING Frame 182: block %d, %d entries\n", block, count );

}

/*****************************************************************************/

/*****************************************************************************/
/*
This function is called when a frame 183 is RX'ed.
*/
/*****************************************************************************/

void
fioman_rx_frame_183
(
	FIOMSG_RX_FRAME		*p_rx_frame		/* Frame received */
)
{
	/*FIOMAN_SYS_FIOD		*p_sys_fiod;*/	/* For access to System info */

	/* Get access to system info */
	/*p_sys_fiod = (FIOMAN_SYS_FIOD *)p_rx_frame->fioman_context;*/
	
/*pr_debug( "UPDATING Frame 183\n" );*/
}

/*****************************************************************************/
/*****************************************************************************/
/*
This function is called when a frame 188 is RX'ed.
*/
/*****************************************************************************/

void
fioman_rx_frame_188
(
	FIOMSG_RX_FRAME		*p_rx_frame		/* Frame received */
)
{
	/*FIOMAN_SYS_FIOD		*p_sys_fiod;*/	/* For access to System info */

	/* Get access to system info */
	/*p_sys_fiod = (FIOMAN_SYS_FIOD *)p_rx_frame->fioman_context;*/
	
/*pr_debug( "UPDATING Frame 188\n" );*/
}

/*****************************************************************************/
/*****************************************************************************/
/*
This function is called when a frame 189 is RX'ed.
*/
/*****************************************************************************/

void
fioman_rx_frame_189
(
	FIOMSG_RX_FRAME		*p_rx_frame		/* Frame received */
)
{
	FIOMAN_SYS_FIOD		*p_sys_fiod;	/* For access to System info */
	unsigned long flags;

	/* Get access to system info */
	p_sys_fiod = (FIOMAN_SYS_FIOD *)p_rx_frame->fioman_context;

	/* Save data into FIOD System buffers */
	spin_lock_irqsave(&p_sys_fiod->lock, flags);
	if (FIOMSG_PAYLOAD(p_rx_frame)->frame_info[30] & 0x1) {
		p_sys_fiod->cmu_config_change_count++;
	}
	spin_unlock_irqrestore(&p_sys_fiod->lock, flags);
}

/*****************************************************************************/
/*
This function is called when a frame 195 is RX'ed.
*/
/*****************************************************************************/

void
fioman_rx_frame_195
(
	FIOMSG_RX_FRAME		*p_rx_frame		/* Frame received */
)
{
	FIOMAN_SYS_FIOD		*p_sys_fiod;	/* For access to System info */
	unsigned long flags;

	/* Get access to system info */
	p_sys_fiod = (FIOMAN_SYS_FIOD *)p_rx_frame->fioman_context;

	/* Save data into FIOD System buffers */
	spin_lock_irqsave(&p_sys_fiod->lock, flags);
	if (FIOMSG_PAYLOAD(p_rx_frame)->frame_info[18] & 0x1) {
		p_sys_fiod->cmu_config_change_count++;
	}
	spin_unlock_irqrestore(&p_sys_fiod->lock, flags);
}
/*****************************************************************************/

/*****************************************************************************/
/*****************************************************************************/
/*
This function is called when a frame 209 is RX'ed.
*/
/*****************************************************************************/

void
fioman_rx_frame_209
(
	FIOMSG_RX_FRAME		*p_rx_frame		/* Frame received */
)
{
	FIOMAN_SYS_FIOD		*p_sys_fiod;	/* For access to System info */
	unsigned long flags;

	/* Get access to system info */
	p_sys_fiod = (FIOMAN_SYS_FIOD *)p_rx_frame->fioman_context;

	/* Save data into FIOD System buffers */
	spin_lock_irqsave(&p_sys_fiod->lock, flags);
	if (FIOMSG_PAYLOAD(p_rx_frame)->frame_info[30] & 0x1) {
		p_sys_fiod->cmu_config_change_count++;
	}
	spin_unlock_irqrestore(&p_sys_fiod->lock, flags);
}

/*****************************************************************************/
/*****************************************************************************/
/*
This function is called when a frame 211 is RX'ed.
*/
/*****************************************************************************/

void
fioman_rx_frame_211
(
	FIOMSG_RX_FRAME		*p_rx_frame		/* Frame received */
)
{
	FIOMAN_SYS_FIOD		*p_sys_fiod;	/* For access to System info */
	unsigned long flags;

	/* Get access to system info */
	p_sys_fiod = (FIOMAN_SYS_FIOD *)p_rx_frame->fioman_context;

	/* Save data into FIOD System buffers */
	spin_lock_irqsave(&p_sys_fiod->lock, flags);
	if (FIOMSG_PAYLOAD(p_rx_frame)->frame_info[30] & 0x1) {
		p_sys_fiod->cmu_config_change_count++;
	}
	spin_unlock_irqrestore(&p_sys_fiod->lock, flags);
}

