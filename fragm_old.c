#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/list.h>
#include <linux/mm.h>
#include <linux/mmzone.h>
#include <linux/module.h>
#include <linux/sched.h>
#include <linux/pageblock-flags.h>
#include <linux/proc_fs.h>
#include <linux/uaccess.h>

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Hilbert Chen");
MODULE_DESCRIPTION("Hijacking module of linux kernel for controlled memory contiguity.");
MODULE_VERSION("0.01");

// The module hijacks the get_page_from_free_area_fptr symbol exposed by the modifed kernel

// Used to backup function pointer
static get_page_from_free_area_sig original_fptr;
// Extfrag granularity
static unsigned int fragm_order = 9;
// Bounds of fragm_order
#define MIN_FRAGM_ORDER 3
#define MAX_FRAGM_ORDER 10

// Handling procfs logic
static ssize_t fragm_order_write(struct file *file, const char __user *buffer,
				 size_t count, loff_t *ppos);
static ssize_t fragm_order_read(struct file *file, char __user *user_buf,
				size_t count, loff_t *ppos);
static ssize_t seize_enable_write(struct file *file, const char __user *buffer,
				 size_t count, loff_t *ppos);
static ssize_t seize_enable_read(struct file *file, char __user *user_buf,
				size_t count, loff_t *ppos);

// Define procfs ops
static const struct proc_ops proc_fragm_order_ops = {
	.proc_write = fragm_order_write,
	.proc_read = fragm_order_read,
};

static const struct proc_ops proc_seize_enable_ops = {
	.proc_write = seize_enable_write,
	.proc_read = seize_enable_read,
};

// Write handler of fragm_order
static ssize_t fragm_order_write(struct file *file, const char __user *buffer,
				 size_t count, loff_t *ppos)
{
	char buf[4];
	unsigned int new_order;

	if (count >= sizeof(buf))
		return -EINVAL;

	// copy bytes from user to kernel space
	if (copy_from_user(buf, buffer, count))
		return -EFAULT;

	buf[count] = '\0';

	if (kstrtouint(buf, 10, &new_order))
		return -EINVAL;

	// check if new value is within the allowed range
	if (new_order >= MIN_FRAGM_ORDER && new_order <= MAX_FRAGM_ORDER) {
    printk(KERN_INFO "XXX: set, %u\n", new_order);
		fragm_order = new_order;
	} else {
		printk(KERN_WARNING
		       "XXX: invalid write - fragm_order out of bound\n");
		return -EINVAL;
	}

	return count;
}

// Read handler of fragm_order
static ssize_t fragm_order_read(struct file *file, char __user *user_buf,
				size_t count, loff_t *ppos)
{
	char buf[4];
	int len;

	// convert to string
	len = snprintf(buf, sizeof(buf), "%u\n", fragm_order);

	// copy to user and update the offset (*ppos)
	if (*ppos > 0 || count < len) // check for EOF or buffer too small
		return 0;
	if (copy_to_user(user_buf, buf, len))
		return -EFAULT;

	*ppos += len;

	return len;
}

// Write handler of seize_enable
static ssize_t seize_enable_write(struct file *file, const char __user *buffer,
				 size_t count, loff_t *ppos)
{
	char buf[4];
	unsigned int enable;

	if (count >= sizeof(buf))
		return -EINVAL;

	// copy bytes from user to kernel space
	if (copy_from_user(buf, buffer, count))
		return -EFAULT;

	buf[count] = '\0';

	if (kstrtouint(buf, 10, &enable))
		return -EINVAL;

	// check if new value is within the allowed range
	if (enable != 0) {
    printk(KERN_INFO "XXX: set seize_enable\n");
		hpage_seize_list_enable = true;
	} else {
		printk(KERN_INFO "XXX: unset seize_enable\n");
		hpage_seize_list_enable = false;
    // free the seize list
    seize_list_free();
	}

	return count;
}

// Read handler of seize_enable
static ssize_t seize_enable_read(struct file *file, char __user *user_buf,
				size_t count, loff_t *ppos)
{
	char buf[4];
	int len;

	// convert to string
	len = snprintf(buf, sizeof(buf), "%u\n", hpage_seize_list_enable);

	// copy to user and update the offset (*ppos)
	if (*ppos > 0 || count < len) // check for EOF or buffer too small
		return 0;
	if (copy_to_user(user_buf, buf, len))
		return -EFAULT;

	*ppos += len;

	return len;
}

// Create the proc file
static int create_proc_fragm_order(void)
{
	struct proc_dir_entry *entry;

	entry = proc_create("fragm_order", 0666, NULL, &proc_fragm_order_ops);
	if (!entry)
		return -ENOMEM;

	return 0;
}

// Remove the proc file
static void remove_proc_fragm_order(void)
{
	remove_proc_entry("fragm_order", NULL);
}

// Create the proc file
static int create_proc_seize_enable(void)
{
	struct proc_dir_entry *entry;

	entry = proc_create("seize_enable", 0666, NULL, &proc_seize_enable_ops);
	if (!entry)
		return -ENOMEM;

	return 0;
}

// Remove the proc file
static void remove_proc_seize_enable(void)
{
	remove_proc_entry("seize_enable", NULL);
}

static inline unsigned long page_alignment_mask(void)
{
	// calculate the alignment mask based on the fragm_order
	return (1UL << fragm_order) - 1;
}

static __always_inline bool is_aligned(struct page *page)
{
	// check if the physical address is aligned to our order
	return (page_to_pfn(page) & page_alignment_mask()) == 0;
}

struct page *get_aligned_page_from_free_area(struct free_area *area,
					     int migratetype)
{
	struct task_struct *task = current;
	struct page *page;
	// if the current task comm is not fragm-user, call the original function
  // Note: this should not happen in current implementation
	if (strcmp(task->comm, "fragm_user") != 0) {
		return original_fptr(area, migratetype);
	}
	// search through a free list for given migratetype
	list_for_each_entry (page, &area->free_list[migratetype], lru) {
		if (is_aligned(page)) {
			// printk(KERN_INFO "AAA: %lx\n", page_to_pfn(page));
			return page;
		}
	}
	
  // if not found, return NULL
  // return NULL;
  // if not found, fall back to the original function
  return original_fptr(area, migratetype);
}

// On module load, replace the original function with my custom function, atomically
static int __init my_module_init(void)
{
	printk(KERN_INFO "XXX: fragm-alloc module loaded\n");

	if (create_proc_fragm_order()) {
		printk(KERN_ERR "Error creating /proc entry\n");
		return -ENOMEM;
	}

  if (create_proc_seize_enable()) {
    printk(KERN_ERR "Error creating /proc entry\n");
    return -ENOMEM;
  }

  seize_list_init();

	original_fptr = get_page_from_free_area_fptr;
	// get_page_from_free_area_fptr = get_aligned_page_from_free_area;
	__atomic_store_n(&get_page_from_free_area_fptr,
			 get_aligned_page_from_free_area, __ATOMIC_SEQ_CST);
	return 0;
}

// Restore the original function, atomically
static void __exit my_module_exit(void)
{
	printk(KERN_INFO "XXX: fragm-alloc module unloaded\n");

	// get_page_from_free_area_fptr = original_fptr;
	__atomic_store_n(&get_page_from_free_area_fptr, original_fptr,
			 __ATOMIC_SEQ_CST);

  seize_list_free();

	remove_proc_fragm_order();
  remove_proc_seize_enable();
}

module_init(my_module_init);
module_exit(my_module_exit);
