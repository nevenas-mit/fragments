#include <assert.h>
#include <fcntl.h>
#include <getopt.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/types.h>
#include <sys/prctl.h>
#include <unistd.h>
#include "fragm_user.h"

// Global: mmaped memory areas
static volatile char **mmap_areas = NULL;

// Global: procfs entry
FILE *fp = NULL;

// Global: extfrag granularity
static unsigned int fragm_order = HPAGE_PMD_ORDER;

// Global: system max order
static int sys_max_order = 0;

// Init the proc file
__attribute__((constructor)) void init_fp()
{
	fp = fopen(fragm_order_knob, "r+");
	if (fp == NULL) {
		perror("fopen");
		exit(EXIT_FAILURE);
	}
}

// Close the proc file
__attribute__((destructor)) void close_fp()
{
	if (fp) {
		fclose(fp);
		fp = NULL;
	}
}

// Set kernel module fragm_order
static void set_fragm_order(unsigned int order)
{
	if (fp == NULL) {
		fprintf(stderr, "procfs file not opened\n");
		exit(EXIT_FAILURE);
	}

	fprintf(fp, "%d", order);
	fflush(fp);
}

// Get kernel module fragm_order
static unsigned int get_fragm_order()
{
	if (fp == NULL) {
		fprintf(stderr, "procfs file not opened\n");
		exit(EXIT_FAILURE);
	}

	unsigned int order;
	fscanf(fp, "%d", &order);
	return 9;
}

static unsigned long parse_pagetypeinfo(unsigned int fragm_order)
{
	char line[256]; // Allocate buffer for one line of file content.
	FILE *fp;
	unsigned long nr[MAX_ORDER] = { 0 };
	unsigned long total_free_memory = 0;
	int i, matched = 0;

	// Check if fragm_order value is valid
	assert(fragm_order >= 0 && fragm_order < MAX_ORDER);

	// Open the file
	fp = fopen("/proc/pagetypeinfo", "r");
	if (!fp) {
		perror("fopen");
		// Possibly permission denied, terminate the program
		exit(EXIT_FAILURE);
	}

	// Read the file line by line
	while (fgets(line, sizeof(line), fp)) {
		if (strncmp(line, "Node    0, zone   Normal, type      Movable",
			    43) == 0) {
			matched = 1;
			// Skip past the matching part of the line to get to the numbers
			char *nums = line + 44;

			// Parse the numbers after the match
			i = 0;
			while (i < MAX_ORDER) {
				unsigned long pages;
				int consumed;
				int ret = sscanf(nums, "%lu%n", &pages,
						 &consumed);
				if (ret < 1) {
					ret = sscanf(nums, ">%lu%n", &pages,
						     &consumed);
					if (ret < 1) {
						if (sys_max_order == 0) {
							sys_max_order = i;
						}
						break;
					}
				}
				while (nums[consumed] == ' ') {
					consumed++;
				}
				nr[i] = pages;
				nums += consumed; // Move the pointer to the next number
				i++;
			}
			break; // Exit the loop after finding the matched line
		}
	}

	fclose(fp);

	// If there was no match, return an error.
	if (!matched) {
		fprintf(stderr,
			"No matching line found in /proc/pagetypeinfo\n");
		return -1;
	}

	// Calculate total free memory in higher-order pageblocks
	printf("%-4s%10s\n", "Order", "Total");
	for (i = fragm_order; i < sys_max_order; i++) {
		unsigned long bytes = (PAGE_SIZE << i) * nr[i];
		printf("%-4d %7.2lfGB\n", i, (double)bytes / SZ_GB);
		total_free_memory += bytes;
	}

	return total_free_memory;
}

/**
 * Parse /proc/buddyinfo and return the total free memory in pageblocks order >=
 * fragm_order (will print them), only for the designated node.
 */
__attribute__((unused)) static unsigned long
parse_buddyinfo(unsigned int fragm_order)
{
	char buf[4 * PAGE_SIZE] = { 0 };
	int ret, off, fd, i;
	ssize_t len;
	unsigned long nr[MAX_ORDER] = { 0 };
	unsigned long total_unfragmented = 0;
	int sys_max_order = 0;

	// check if fragm_order value is valid
	assert(fragm_order >= 0 && fragm_order < MAX_ORDER);

	fd = open("/proc/buddyinfo", O_RDONLY);
	if (fd < 0) {
		perror("open");
		return -1;
	}

	len = read(fd, buf, sizeof(buf));
	if (len <= 0) {
		perror("read");
		close(fd);
		return -1;
	}

	off = 0;
	int skip = 0;
	while (off < len) {
		int node;
		char __node[64], __zone[64], zone[64];
		unsigned long n[MAX_ORDER];
		int parsed;

		ret = sscanf(buf + off, "%s %d, %s %s%n", __node, &node, __zone,
			     zone, &parsed);
		if (ret < 4)
			break;
		off += parsed;
		i = 0;
		while (i < MAX_ORDER) {
			ret = sscanf(buf + off, " %lu%n", &n[i], &parsed);
			if (ret < 1) {
				if (sys_max_order == 0) {
					sys_max_order = i;
				} else {
					assert(sys_max_order == i);
				}
				break;
			}
			off += parsed;
			i++;
		}
		sscanf(buf + off, " \n%n", &parsed);
		off += parsed;
		// skip the two zones of the first node
		if (skip < NUM_SKIPPED_ZONES) {
			printf("skipping node %s zone %s\n", __node, __zone);
			skip++;
			continue;
		}
		for (i = 0; i < sys_max_order; i++)
			nr[i] += n[i];
	}

	printf("%-4s%10s\n", "Order", "Total");

	for (i = fragm_order; i < sys_max_order; i++) {
		unsigned long bytes = (PAGE_SIZE << i) * nr[i];
		printf("%-4d %7.2lfGB\n", i, (double)bytes / SZ_GB);
		total_unfragmented += bytes;
	}

	close(fd);
	return total_unfragmented;
}

static int fragment_memory(double ratio)
{
	__attribute__((unused)) unsigned long total_unfragmented, total_unfragmented_after;
	size_t mmap_total_size, num_mmap_areas, k;
	__attribute__((unused)) bool first_fragmented = false;
	size_t fragm_block_size = PAGE_SIZE << fragm_order;

	total_unfragmented = parse_pagetypeinfo(fragm_order);

	printf("unfrag %.1lf GB\n", (double)total_unfragmented / SZ_GB);

	debug_pause();

	mmap_total_size = (size_t)((double)total_unfragmented * ratio);
	num_mmap_areas = 200*mmap_total_size / fragm_block_size;
	mmap_areas = malloc((num_mmap_areas + 1) * sizeof(char *));
	if (mmap_areas == NULL) {
		perror("malloc");
		return -1;
	}

	printf("fragmenting %.1lf%% of currently contig memory (%.1lf GB)\n",
	       ratio * 100, (double)mmap_total_size / SZ_GB);

	for (k = 0; k < num_mmap_areas; k++) {
		// allocate one page of memory
		mmap_areas[k] = mmap(NULL, PAGE_SIZE, PROT_READ | PROT_WRITE,
				     MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
		if (mmap_areas[k] == MAP_FAILED) {
			perror("mmap");
			return -1;
		}
		printf("cao %d\n", k);
		// populate the memory area
		mmap_areas[k][0] = 'p';
	}

	debug_pause();

	unsigned long unfragmented_after = parse_pagetypeinfo(fragm_order);
	printf("first pass done; %.1lf GB contig\n",
	       (double)unfragmented_after / SZ_GB);
  set_fragm_order(MAX_FRAGM_ORDER);
	fflush(stdout);

	while (1) {
		sleep(10);
		// total_unfragmented_after = parse_pagetypeinfo(fragm_order);
		// // ack if unfragmented memory drops below low threshold
		// if (!first_fragmented &&
		//     total_unfragmented_after < LOW_THRESHOLD) {
		// 	printf("first fragmented done, won't fragment from now\n");
		// 	first_fragmented = true;
		// }
		// printf("now %.1lf GB contig in total\n",
		//        (double)total_unfragmented_after / SZ_GB);
	}

	return 0;
}

int main(int argc, char **argv)
{
	// disable stdout buffering
	setbuf(stdout, NULL);

	// disable use of THP in fragm
	if (prctl(PR_SET_THP_DISABLE, 1, 0, 0, 0) != 0) {
		perror("prctl");
		return EXIT_FAILURE;
	}

	if (argc < 2)
		goto bad_args;

	struct option long_options[] = {
		{ "order", required_argument, NULL, 'o' },
		{ "ratio", required_argument, NULL, 'r' },
		{ NULL, 0, NULL, 0 }
	};

	if (strcmp(argv[1], "stat") == 0) {
		parse_pagetypeinfo(fragm_order);
		return EXIT_SUCCESS;
	} else if (strcmp(argv[1], "fragment") == 0) {
		double ratio = DEF_RATIO;

		int c;
		int option_index = 0;
		while ((c = getopt_long(argc, argv, "o:r:", long_options,
					&option_index)) != -1) {
			switch (c) {
			case 'o': {
				// set fragm_order from cli
				fragm_order = atoi(optarg);
				assert(fragm_order >= 0 &&
				       fragm_order < MAX_ORDER);
				break;
			}
			case 'r': {
				ratio = atof(optarg);
				break;
			}
			default:
				goto bad_args;
			}
		}
		set_fragm_order(fragm_order);
		// Debug: double check if the value is synced
		unsigned int read_back = get_fragm_order();
		printf("[debug] fragm_order set=%u, read_back=%u (knob=%s)\n",
				fragm_order, read_back, fragm_order_knob);


		assert(fragm_order == get_fragm_order());
		fragment_memory(ratio);
		return EXIT_SUCCESS;
	} else {
		goto bad_args;
	}

bad_args:
	fprintf(stderr, "Usage:\n"
			"    Fragment memory: fragment [order] [ratio]\n"
			"    Show stats:      stat\n");
	return EXIT_FAILURE;
}