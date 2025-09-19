#include <linux/mmzone.h>
#include <linux/module.h>
#include <linux/proc_fs.h>
#include <linux/compaction.h>
#include "fragm_utils.h"

// Bring declarations to head of the file
static ssize_t fragm_order_write(struct file *file, const char __user *buffer,
				 size_t count, loff_t *ppos);
static ssize_t fragm_order_read(struct file *file, char __user *user_buf,
				size_t count, loff_t *ppos);
static ssize_t grab_enable_write(struct file *file, const char __user *buffer,
				 size_t count, loff_t *ppos);
static ssize_t grab_enable_read(struct file *file, char __user *user_buf,
				size_t count, loff_t *ppos);
static ssize_t kcompactd_enable_write(struct file *file,
				      const char __user *buffer, size_t count,
				      loff_t *ppos);
static ssize_t kcompactd_enable_read(struct file *file, char __user *user_buf,
				     size_t count, loff_t *ppos);
static ssize_t kcompactd_reset_write(struct file *file,
				     const char __user *buffer, size_t count,
				     loff_t *ppos);
static ssize_t kcompactd_reset_read(struct file *file, char __user *user_buf,
				    size_t count, loff_t *ppos);

// Define procfs ops
static const struct proc_ops proc_fragm_order_ops = {
	.proc_write = fragm_order_write,
	.proc_read = fragm_order_read,
};

static const struct proc_ops proc_grab_enable_ops = {
	.proc_write = grab_enable_write,
	.proc_read = grab_enable_read,
};

static const struct proc_ops proc_kcompactd_enable_ops = {
	.proc_write = kcompactd_enable_write,
	.proc_read = kcompactd_enable_read,
};

static const struct proc_ops proc_kcompactd_reset_ops = {
	.proc_write = kcompactd_reset_write,
	.proc_read = kcompactd_reset_read,
};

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

	if (new_order == MAX_FRAGM_ORDER) {
		// report the number of aligned pages allocated in the previous fragm_order
		printk(KERN_INFO "[CP] num_allocated_aligned_pages: %u, %llu\n",
		       fragm_order, num_allocated_aligned_pages);
		__atomic_store_n(&fragm_order, new_order, __ATOMIC_SEQ_CST);
	} else if (new_order >= MIN_FRAGM_ORDER &&
		   new_order < MAX_FRAGM_ORDER) {
		// set order and reset the counter, atomically
		printk(KERN_INFO "[CP] set, %u\n", new_order);
		__atomic_store_n(&fragm_order, new_order, __ATOMIC_SEQ_CST);
		__atomic_store_n(&num_allocated_aligned_pages, 0,
				 __ATOMIC_SEQ_CST);
		// starting a new run of fragmentation, drain all pcp lists
		printk(KERN_INFO
		       "[CP] draining all pcp lists of node %d, zone %s\n",
		       fragm_target_node, fragm_target_zone->name);
		drain_all_pages(fragm_target_zone);
	} else {
		printk(KERN_WARNING
		       "[CP] invalid write - fragm_order out of bound\n");
		return -EINVAL;
	}

	return count;
}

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

static ssize_t grab_enable_write(struct file *file, const char __user *buffer,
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
		printk(KERN_INFO "[CP] set grab_enable\n");
		hpage_grab_list_enable = true;
	} else {
		printk(KERN_INFO "[CP] unset grab_enable\n");
		hpage_grab_list_enable = false;
		// free the grab list
		grab_list_free();
	}

	return count;
}

static ssize_t grab_enable_read(struct file *file, char __user *user_buf,
				size_t count, loff_t *ppos)
{
	char buf[4];
	int len;

	// convert to string
	len = snprintf(buf, sizeof(buf), "%u\n", hpage_grab_list_enable);

	// copy to user and update the offset (*ppos)
	if (*ppos > 0 || count < len) // check for EOF or buffer too small
		return 0;
	if (copy_to_user(user_buf, buf, len))
		return -EFAULT;

	*ppos += len;

	return len;
}

static ssize_t kcompactd_enable_write(struct file *file,
				      const char __user *buffer, size_t count,
				      loff_t *ppos)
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
		printk(KERN_INFO "[CP] enabled kcompactd\n");
		kcompactd_enable = true;
	} else {
		printk(KERN_INFO "[CP] disabled kcompactd\n");
		kcompactd_enable = false;
	}

	return count;
}

static ssize_t kcompactd_enable_read(struct file *file, char __user *user_buf,
				     size_t count, loff_t *ppos)
{
	char buf[4];
	int len;

	// convert to string
	len = snprintf(buf, sizeof(buf), "%u\n", kcompactd_enable);

	// copy to user and update the offset (*ppos)
	if (*ppos > 0 || count < len) // check for EOF or buffer too small
		return 0;
	if (copy_to_user(user_buf, buf, len))
		return -EFAULT;

	*ppos += len;

	return len;
}

static ssize_t kcompactd_reset_write(struct file *file,
				     const char __user *buffer, size_t count,
				     loff_t *ppos)
{
	char buf[4];
	unsigned int reset;

	if (count >= sizeof(buf))
		return -EINVAL;

	// copy bytes from user to kernel space
	if (copy_from_user(buf, buffer, count))
		return -EFAULT;

	buf[count] = '\0';

	if (kstrtouint(buf, 10, &reset))
		return -EINVAL;

	if (reset != 0) {
		printk(KERN_INFO
		       "[CP] resetting kcompactd cached states of node %d, zone %s\n",
		       fragm_target_node, fragm_target_zone->name);
		__reset_pageblock_skip_zone(fragm_target_zone);
	}

	return count;
}

static ssize_t kcompactd_reset_read(struct file *file, char __user *user_buf,
				    size_t count, loff_t *ppos)
{
	// no need to read, just return 0
	return 0;
}

int create_proc_fragm_order(void)
{
	struct proc_dir_entry *entry;

	entry = proc_create("fragm_order", 0666, NULL, &proc_fragm_order_ops);
	if (!entry)
		return -ENOMEM;

	return 0;
}

void remove_proc_fragm_order(void)
{
	remove_proc_entry("fragm_order", NULL);
}

int create_proc_grab_enable(void)
{
	struct proc_dir_entry *entry;

	entry = proc_create("grab_enable", 0666, NULL, &proc_grab_enable_ops);
	if (!entry)
		return -ENOMEM;

	return 0;
}

int create_proc_kcompactd_enable(void)
{
	struct proc_dir_entry *entry;

	entry = proc_create("kcompactd_enable", 0666, NULL,
			    &proc_kcompactd_enable_ops);
	if (!entry)
		return -ENOMEM;

	return 0;
}

void remove_proc_kcompactd_enable(void)
{
	remove_proc_entry("kcompactd_enable", NULL);
}

void remove_proc_grab_enable(void)
{
	remove_proc_entry("grab_enable", NULL);
}

int create_proc_kcompactd_reset(void)
{
	struct proc_dir_entry *entry;

	entry = proc_create("kcompactd_reset", 0666, NULL,
			    &proc_kcompactd_reset_ops);
	if (!entry)
		return -ENOMEM;

	return 0;
}

void remove_proc_kcompactd_reset(void)
{
	remove_proc_entry("kcompactd_reset", NULL);
}