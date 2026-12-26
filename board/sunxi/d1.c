// SPDX-License-Identifier: GPL-2.0+
/*
 * (C) Copyright 2012-2013 Henrik Nordstrom <henrik@henriknordstrom.net>
 * (C) Copyright 2013 Luke Kenneth Casson Leighton <lkcl@lkcl.net>
 *
 * (C) Copyright 2007-2011
 * Allwinner Technology Co., Ltd. <www.allwinnertech.com>
 * Tom Cubie <tangliang@allwinnertech.com>
 *
 * Copyright (C) 2018 Bin Meng <bmeng.cn@gmail.com>
 * Copyright (C) 2026 khaliforce <kforce@gmail.com>
 */

#include <cpu.h>
#include <dm.h>
#if CONFIG_IS_ENABLED(MQPRO_BOOTLOG)
#include <mqpro_bootlog.h>
#include <lmb.h>
#include <bootm.h>
#include <cpu_func.h>
#endif
#include <fdt_support.h>
#include <fdtdec.h>
#include <init.h>
#include <ram.h>
#include <spl.h>
#include <sunxi_image.h>
#include <linux/string.h>
#include <asm/csr.h>
#include <asm/global_data.h>
#include <asm/io.h>

#define D1_SPL_HEADER ((struct boot_file_head *)CONFIG_SUNXI_SRAM_ADDRESS)
#define D1_TOC_HEADER ((struct toc0_main_info *)CONFIG_SUNXI_SRAM_ADDRESS)
#define D1_BOOT_MMC0 0
#define D1_BOOT_MMC2 2
#define D1_BOOT_SPI 3
#define D1_BOOT_MMC0_HIGH 0x10
#define D1_BOOT_MMC2_HIGH 0x12

DECLARE_GLOBAL_DATA_PTR;

static int d1_boot_source(void)
{
	if (!memcmp(D1_SPL_HEADER->magic, BOOT0_MAGIC, 8))
		return readb(&D1_SPL_HEADER->boot_media);
	if (!memcmp(D1_TOC_HEADER->name, TOC0_MAIN_INFO_NAME, 8))
		return readb(&D1_TOC_HEADER->platform[0]);

	return -1;
}

u32 spl_boot_device(void)
{
	switch (d1_boot_source()) {
	case D1_BOOT_MMC0:
	case D1_BOOT_MMC0_HIGH:
		return BOOT_DEVICE_MMC1;
	case D1_BOOT_MMC2:
	case D1_BOOT_MMC2_HIGH:
		return BOOT_DEVICE_MMC2;
	case D1_BOOT_SPI:
		return BOOT_DEVICE_SPI;
	default:
		return BOOT_DEVICE_BOARD;
	}
}

static unsigned long d1_spl_size(void)
{
	if (!memcmp(D1_SPL_HEADER->magic, BOOT0_MAGIC, 8))
		return readl(&D1_SPL_HEADER->length);
	if (!memcmp(D1_TOC_HEADER->name, TOC0_MAIN_INFO_NAME, 8))
		return readl(&D1_TOC_HEADER->length);

	return 0;
}

unsigned long spl_mmc_get_uboot_raw_sector(struct mmc *mmc,
					unsigned long raw_sector)
{
	unsigned long size = d1_spl_size();
	unsigned long sector = max(raw_sector, size / 512);
	int source = d1_boot_source();

	if (source == D1_BOOT_MMC0_HIGH || source == D1_BOOT_MMC2_HIGH)
		sector += (128 - 8) * 2;

	printf("SPL size = %lu, sector = %lu\n", size, sector);

	return sector;
}

#if defined(CONFIG_XPL_BUILD)
#if CONFIG_IS_ENABLED(MQPRO_BOOTLOG)
/* The D1 SPL BSS lives in DRAM. Keep early state in the loaded SRAM image. */
static struct {
	u32 next;
	u32 used;
	u8 data[4096];
} spl_log __section(".data") = {};

static fdt32_t *spl_log_size;

void mqpro_bootlog_putc(char ch)
{
	spl_log.data[spl_log.next++] = ch;
	if (spl_log.next == sizeof(spl_log.data))
		spl_log.next = 0;
	if (spl_log.used < sizeof(spl_log.data))
		spl_log.used++;
}

static void mqpro_spl_log_setup(void *fdt, const struct ram_info *info)
{
	const fdt32_t *prop;
	fdt32_t *size;
	int chosen, len;

	if (info->base != CFG_SYS_SDRAM_BASE ||
	    info->size < MQPRO_LOG_ADDR - CFG_SYS_SDRAM_BASE + MQPRO_LOG_SIZE)
		return;

	chosen = fdt_path_offset(fdt, "/chosen");
	if (chosen < 0)
		return;

	prop = fdt_getprop(fdt, chosen, "widora,mqpro-bootlog", &len);
	if (!prop || len != 3 * sizeof(*prop) ||
	    fdt32_to_cpu(prop[0]) != MQPRO_LOG_ADDR ||
	    fdt32_to_cpu(prop[1]) != MQPRO_LOG_SIZE || prop[2])
		return;

	size = fdt_getprop_w(fdt, chosen, "widora,mqpro-spl-log-size", &len);
	if (size && len == sizeof(*size) && !*size)
		spl_log_size = size;
}

void spl_board_prepare_for_boot(void)
{
	struct mqpro_log *log = (void *)MQPRO_LOG_ADDR;
	u32 tail = spl_log.used - spl_log.next;

	if (!spl_log_size || !spl_log.used)
		return;

	memset(log, 0, sizeof(*log));
	mqpro_log_init(log);
	memcpy(log->data, spl_log.data + spl_log.next, tail);
	memcpy(log->data + tail, spl_log.data, spl_log.next);
	log->start = spl_log.used;
	log->size = spl_log.used;
	flush_dcache_range(MQPRO_LOG_ADDR, MQPRO_LOG_ADDR + MQPRO_LOG_SIZE);
	*spl_log_size = cpu_to_fdt32(spl_log.used);
}
#endif

int spl_board_init_f(void)
{
	struct udevice *dev;
	int ret;

	ret = cpu_probe_all();
	if (ret)
		debug("CPU init failed: %d\n", ret);

	ret = uclass_get_device(UCLASS_RAM, 0, &dev);
	if (ret)
		return ret;

	/* Preserve the tested cache and prefetch state. */
	csr_set(0x7c0, 0x638000);
	csr_write(0x7c2, 0x70013);
	csr_write(0x7c1, 0x11ff);
	csr_write(0x7c5, 0x16e30c);

	return 0;
}

void spl_perform_board_fixups(struct spl_image_info *image)
{
	struct ram_info info;
	struct udevice *dev;
	int ret;

	ret = uclass_get_device(UCLASS_RAM, 0, &dev);
	if (ret)
		panic("No RAM device\n");
	ret = ram_get_info(dev, &info);
	if (ret)
		panic("No RAM info\n");
	ret = fdt_fixup_memory(image->fdt_addr, info.base, info.size);
	if (ret)
		panic("Failed to update memory DT\n");

#if CONFIG_IS_ENABLED(MQPRO_BOOTLOG)
	if (image->os == IH_OS_OPENSBI)
		mqpro_spl_log_setup(image->fdt_addr, &info);
#endif
}
#else
int board_init(void)
{
	return cpu_probe_all();
}

int dram_init(void)
{
	return fdtdec_setup_mem_size_base();
}

int dram_init_banksize(void)
{
	return fdtdec_setup_memory_banksize();
}

#if CONFIG_IS_ENABLED(MQPRO_BOOTLOG)
static struct mqpro_log *bootlog;
static bool recording;

/* Only accept a fresh handoff from the MQ Pro firmware DT. */
static struct mqpro_log *mqpro_opensbi_log(const void *fdt)
{
	const fdt32_t *prop;
	struct mqpro_log *log;
	phys_addr_t addr = MQPRO_LOG_ADDR;
	int chosen, len;

	chosen = fdt_path_offset(fdt, "/chosen");
	if (chosen < 0)
		return NULL;
	prop = fdt_getprop(fdt, chosen, "widora,mqpro-bootlog", &len);
	if (!prop || len != 3 * sizeof(*prop) ||
	    fdt32_to_cpu(prop[0]) != addr ||
	    fdt32_to_cpu(prop[1]) != MQPRO_LOG_SIZE ||
	    fdt32_to_cpu(prop[2]) != 1)
		return NULL;

	if (lmb_alloc_mem(LMB_MEM_ALLOC_ADDR, 0, &addr, MQPRO_LOG_SIZE,
			  LMB_NOOVERWRITE))
		return NULL;

	log = (struct mqpro_log *)(uintptr_t)addr;
	if (log->sig != MQPRO_LOG_SIG || log->size > sizeof(log->data) ||
	    log->start >= sizeof(log->data) ||
	    (log->size < sizeof(log->data) && log->start != log->size))
		mqpro_log_init(log);

	return log;
}

int board_early_init_r(void)
{
	phys_addr_t addr;

	bootlog = mqpro_opensbi_log(gd->fdt_blob);
	if (!bootlog) {
		if (lmb_alloc_mem(LMB_MEM_ALLOC_ANY, MQPRO_LOG_SIZE, &addr,
				  MQPRO_LOG_SIZE, LMB_NOOVERWRITE))
			return 0;

		bootlog = (struct mqpro_log *)(uintptr_t)addr;
		memset(bootlog, 0, sizeof(*bootlog));
		mqpro_log_init(bootlog);
	}

	recording = true;
	return 0;
}

void mqpro_bootlog_putc(char ch)
{
	if (recording)
		mqpro_log_append(bootlog, ch);
}

void mqpro_bootlog_stop(void)
{
	if (!recording)
		return;
	recording = false;
	flush_dcache_range((ulong)bootlog, (ulong)bootlog + sizeof(*bootlog));
}

/* GRUB still writes to the EFI console after the DT fixup. */
void board_quiesce_devices(void)
{
	mqpro_bootlog_stop();
}

static void mqpro_bootlog_fixup(void *blob)
{
	const char *compat = "ramoops";
	struct fdt_memory region;
	int node;

	if (!bootlog || fdt_node_offset_by_compatible(blob, -1, compat) >= 0)
		return;

	region.start = (uintptr_t)bootlog;
	region.end = region.start + sizeof(*bootlog) - 1;
	if (fdtdec_add_reserved_memory(blob, "ramoops", &region, &compat,
				       1, NULL, 0))
		return;

	node = fdt_node_offset_by_compatible(blob, -1, compat);
	if (node >= 0 && fdt_setprop_u32(blob, node, "console-size",
					 sizeof(*bootlog)))
		fdt_del_node(blob, node);
}
#endif

int ft_board_setup(void *blob, struct bd_info *bd)
{
	int ret = fdt_fixup_memory(blob, gd->ram_base, gd->ram_size);

#if CONFIG_IS_ENABLED(MQPRO_BOOTLOG)
	if (!ret)
		mqpro_bootlog_fixup(blob);
#endif
	return ret;
}
#endif

int board_fit_config_name_match(const char *name)
{
	struct boot_file_head *header = D1_SPL_HEADER;
	const char *wanted = CONFIG_DEFAULT_DEVICE_TREE;

	if (!memcmp(header->spl_signature, SPL_SIGNATURE, 3) &&
	    header->spl_signature[3] >= SPL_DT_HEADER_VERSION &&
	    header->dt_name_offset)
		wanted = (char *)header + header->dt_name_offset;

	if (strcmp(name, wanted))
		return -1;

	if (!memcmp(header->spl_signature, SPL_SIGNATURE, 3) &&
	    header->spl_signature[3] >= SPL_ENV_HEADER_VERSION) {
		if (strlen(name) >= sizeof(header->string_pool))
			return -EINVAL;
		if (header->spl_signature[3] < SPL_DT_HEADER_VERSION)
			header->spl_signature[3] = SPL_DT_HEADER_VERSION;
		strcpy((char *)&header->string_pool, name);
		header->dt_name_offset = offsetof(struct boot_file_head, string_pool);
	}

	return 0;
}
