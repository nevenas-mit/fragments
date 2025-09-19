#ifndef _FRAGM_UTILS_H
#define _FRAGM_UTILS_H
#include <linux/mmzone.h>

// Global variables
extern unsigned int fragm_order;
extern uint64_t num_allocated_aligned_pages;
extern const int fragm_target_node;
extern struct zone *fragm_target_zone;

// Bounds of fragm_order
#define MIN_FRAGM_ORDER 3
#define MAX_FRAGM_ORDER 11 // 11 means no fragmentation

// Main hijacked function
typedef struct page *(*__rmqueue_t)(struct zone *, unsigned int, int,
				    unsigned int);

struct page *__rmqueue_hijacked(struct zone *zone, unsigned int order,
				int migratetype, unsigned int alloc_flags);

// Declare the procfs creation / removal functions
int create_proc_fragm_order(void);
void remove_proc_fragm_order(void);
int create_proc_grab_enable(void);
void remove_proc_grab_enable(void);
int create_proc_kcompactd_enable(void);
void remove_proc_kcompactd_enable(void);
int create_proc_kcompactd_reset(void);
void remove_proc_kcompactd_reset(void);

// Helper macro for creating proc entries
#define CREATE_PROC_ENTRY(name) \
  if (create_proc_##name()) { \
    printk(KERN_ERR "Error creating /proc entry: %s\n", #name); \
    return -ENOMEM; \
  }

#endif // _FRAGM_UTILS_H