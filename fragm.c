#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/list.h>
#include <linux/mmzone.h>
#include <linux/module.h>
#include <linux/sched.h>
#include <linux/pageblock-flags.h>
#include <linux/proc_fs.h>
#include <linux/uaccess.h>
#include <linux/kconfig.h>
#include <linux/compaction.h>
#include "fragm_utils.h"

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Hilbert Chen");
MODULE_DESCRIPTION("Linux kernel module for controlled memory fragmentation.");
MODULE_VERSION("1.00");

// Global variables
// ----------------
// Fragmentation granularity
unsigned int fragm_order = MAX_FRAGM_ORDER;
// Vounter for number of aligned pages allocated
uint64_t num_allocated_aligned_pages = 0;
// Define target node 1, Normal zone (the only zone in the node)
const int fragm_target_node = 1;
struct zone *fragm_target_zone = NULL;
// ----------------

// Backup of original function pointer
static __rmqueue_t __rmqueue_original;

static int __init my_module_init(void)
{
	printk(KERN_INFO "[CP] Load fragm-alloc module\n");

  CREATE_PROC_ENTRY(fragm_order);
  CREATE_PROC_ENTRY(grab_enable);
  CREATE_PROC_ENTRY(kcompactd_enable);
  CREATE_PROC_ENTRY(kcompactd_reset);

	// init target zone to the normal zone of the target node
	fragm_target_zone = &NODE_DATA(fragm_target_node)->node_zones[ZONE_NORMAL];

	// init the grab list
	grab_list_init();

	// backup and replace fptr safely
	__rmqueue_original = __rmqueue_func;
	__atomic_store_n(&__rmqueue_func, __rmqueue_hijacked, __ATOMIC_SEQ_CST);
	return 0;
}

static void __exit my_module_exit(void)
{
	printk(KERN_INFO "[CP] Unload fragm-alloc module\n");

	// remove procfs entries
	remove_proc_fragm_order();
	remove_proc_grab_enable();
	remove_proc_kcompactd_enable();
  remove_proc_kcompactd_reset();

	// restore fptr safely
	__atomic_store_n(&__rmqueue_func, __rmqueue_original, __ATOMIC_SEQ_CST);
}

module_init(my_module_init);
module_exit(my_module_exit);
