/* SPDX-License-Identifier: GPL-2.0+ */
#ifndef __MQPRO_BOOTLOG_H
#define __MQPRO_BOOTLOG_H

#include <linux/types.h>

/* Linux fs/pstore/ram_core.c, console zone without ECC. */
#define MQPRO_LOG_ADDR 0x4c000000UL
#define MQPRO_LOG_SIZE 0x10000
/* Linux fs/pstore/ram_core.c: PERSISTENT_RAM_SIG ("DBGC" in little-endian memory). */
#define MQPRO_LOG_SIG  0x43474244

struct mqpro_log {
	u32 sig;
	u32 start;
	u32 size;
	u8 data[MQPRO_LOG_SIZE - 3 * sizeof(u32)];
};

static inline void mqpro_log_init(struct mqpro_log *log)
{
	log->sig = MQPRO_LOG_SIG;
	log->start = 0;
	log->size = 0;
}

static inline void mqpro_log_append(struct mqpro_log *log, char ch)
{
	log->data[log->start++] = ch;
	if (log->start == sizeof(log->data))
		log->start = 0;
	if (log->size < sizeof(log->data))
		log->size++;
}

void mqpro_bootlog_putc(char ch);
void mqpro_bootlog_stop(void);

#endif
