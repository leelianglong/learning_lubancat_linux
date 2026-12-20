// SPDX-License-Identifier: GPL-2.0
/*
 * labram (blk-mq version) - a 16 MiB memory-backed block device.
 * Linux 4.19 external module for learning blk-mq.
 */
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/fs.h>
#include <linux/genhd.h>
#include <linux/blkdev.h>
#include <linux/blk-mq.h>
#include <linux/bio.h>
#include <linux/highmem.h>
#include <linux/vmalloc.h>
#include <linux/numa.h>

#define LABRAM_NAME	"labram"
#define LABRAM_SIZE	(16ULL * 1024 * 1024)

static void *labram_data;
static struct gendisk *labram_disk;
static struct request_queue *labram_queue;
static struct blk_mq_tag_set labram_tag_set;
static int labram_major;
static DEFINE_SPINLOCK(labram_lock);

static blk_status_t labram_queue_rq(struct blk_mq_hw_ctx *hctx,
				    const struct blk_mq_queue_data *bd)
{
	struct request *rq = bd->rq;
	struct req_iterator iter;
	struct bio_vec bvec;
	sector_t sector = blk_rq_pos(rq);
	unsigned int op = req_op(rq);
	u8 *mem = labram_data;

	blk_mq_start_request(rq);

	if (op == REQ_OP_FLUSH) {
		blk_mq_end_request(rq, BLK_STS_OK);
		return BLK_STS_OK;
	}
	if (op != REQ_OP_READ && op != REQ_OP_WRITE) {
		blk_mq_end_request(rq, BLK_STS_NOTSUPP);
		return BLK_STS_OK;
	}
	if (sector > get_capacity(labram_disk) ||
	    blk_rq_sectors(rq) > get_capacity(labram_disk) - sector) {
		blk_mq_end_request(rq, BLK_STS_IOERR);
		return BLK_STS_OK;
	}

	spin_lock(&labram_lock);
	rq_for_each_segment(bvec, rq, iter) {
		unsigned int len = bvec.bv_len;
		size_t off = (size_t)sector << SECTOR_SHIFT;
		void *kaddr;

		kaddr = kmap_atomic(bvec.bv_page);
		if (op == REQ_OP_READ) {
			memcpy(kaddr + bvec.bv_offset, mem + off, len);
			flush_dcache_page(bvec.bv_page);
		} else {
			flush_dcache_page(bvec.bv_page);
			memcpy(mem + off, kaddr + bvec.bv_offset, len);
		}
		kunmap_atomic(kaddr);
		sector += len >> SECTOR_SHIFT;
	}
	spin_unlock(&labram_lock);

	blk_mq_end_request(rq, BLK_STS_OK);
	return BLK_STS_OK;
}

static const struct blk_mq_ops labram_mq_ops = {
	.queue_rq = labram_queue_rq,
};

static const struct block_device_operations labram_fops = {
	.owner = THIS_MODULE,
};

static int __init labram_init(void)
{
	int ret;

	labram_data = vzalloc(LABRAM_SIZE);
	if (!labram_data) {
		pr_err("labram: vzalloc %llu bytes failed\n", LABRAM_SIZE);
		return -ENOMEM;
	}

	labram_major = register_blkdev(0, LABRAM_NAME);
	if (labram_major < 0) {
		pr_err("labram: register_blkdev failed: %d\n", labram_major);
		ret = labram_major;
		goto err_free;
	}

	labram_tag_set.ops = &labram_mq_ops;
	labram_tag_set.nr_hw_queues = 1;
	labram_tag_set.queue_depth = 32;
	labram_tag_set.numa_node = NUMA_NO_NODE;
	labram_tag_set.flags = BLK_MQ_F_SHOULD_MERGE;
	labram_tag_set.timeout = 30 * HZ;

	ret = blk_mq_alloc_tag_set(&labram_tag_set);
	if (ret) {
		pr_err("labram: blk_mq_alloc_tag_set failed: %d\n", ret);
		goto err_unregister;
	}

	labram_queue = blk_mq_init_queue(&labram_tag_set);
	if (IS_ERR(labram_queue)) {
		ret = PTR_ERR(labram_queue);
		labram_queue = NULL;
		pr_err("labram: blk_mq_init_queue failed: %d\n", ret);
		goto err_tag_set;
	}

	blk_queue_flag_set(QUEUE_FLAG_NONROT, labram_queue);
	blk_queue_flag_clear(QUEUE_FLAG_ADD_RANDOM, labram_queue);

	labram_disk = alloc_disk(1);
	if (!labram_disk) {
		ret = -ENOMEM;
		goto err_queue;
	}

	labram_disk->major = labram_major;
	labram_disk->first_minor = 0;
	labram_disk->fops = &labram_fops;
	labram_disk->queue = labram_queue;
	strlcpy(labram_disk->disk_name, LABRAM_NAME, DISK_NAME_LEN);
	set_capacity(labram_disk, LABRAM_SIZE >> SECTOR_SHIFT);
	add_disk(labram_disk);

	pr_info("labram: blk-mq loaded, %u MiB, major=%d, hw_queues=1, depth=32\n",
		(unsigned int)(LABRAM_SIZE >> 20), labram_major);
	return 0;

err_queue:
	blk_cleanup_queue(labram_queue);
err_tag_set:
	blk_mq_free_tag_set(&labram_tag_set);
err_unregister:
	unregister_blkdev(labram_major, LABRAM_NAME);
err_free:
	vfree(labram_data);
	labram_data = NULL;
	return ret;
}

static void __exit labram_exit(void)
{
	del_gendisk(labram_disk);
	blk_cleanup_queue(labram_queue);
	blk_mq_free_tag_set(&labram_tag_set);
	put_disk(labram_disk);
	unregister_blkdev(labram_major, LABRAM_NAME);
	vfree(labram_data);
	labram_data = NULL;
	pr_info("labram: unloaded\n");
}

module_init(labram_init);
module_exit(labram_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("lilianglong");
MODULE_DESCRIPTION("A minimal 16 MiB memory-backed blk-mq block device for Linux 4.19");