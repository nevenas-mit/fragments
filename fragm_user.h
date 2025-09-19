#pragma once

#define NUM_SKIPPED_ZONES 2

#define DEF_KEEP 1
#define DEF_RATIO 0.997
#define MAX_FRAGM_ORDER 11 // 11 means no fragmentation
#define MAX_ORDER 20

#define SZ_GB (1UL << 30)
#define LOW_THRESHOLD SZ_GB / 2
#define HIGH_THRESHOLD 2 * SZ_GB

// #define HPAGE_PMD_ORDER 13
#define HPAGE_PMD_ORDER 9 // 4k page -> 9 or 64k page -> 13

// #define PAGE_SIZE 65536
#define PAGE_SIZE 4096 // 4k page -> or 64k page -> 65536

// procfs knobs
const static char *fragm_order_knob = "/tmp/fragm_order";

// Debug macro
#define DEBUG 0
#define debug_pause()                                                          \
	do {                                                                   \
		if (DEBUG) {                                                   \
			printf("Paused...");                                   \
			getchar();                                             \
		}                                                              \
	} while (0)
