// SPDX-License-Identifier: GPL-2.0
/*
 * labram - a tiny memory-backed block device for learning the block layer.
 * Linux 4.19, external module. 16 MiB, one minor, bio-based make_request.
 */
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/fs.h>
#include <linux/genhd.h>
#include <linux/blkdev.h>
#include <linux/bio.h>
#include <linux/highmem.h>
#include <linux/vmalloc.h>

#define LABRAM_NAME	"labram"
#define LABRAM_SIZE	(16ULL * 1024 * 1024)

static void *labram_data;
static struct gendisk *labram_disk;
static struct request_queue *labram_queue;
static int labram_major;
static DEFINE_SPINLOCK(labram_lock);

static blk_qc_t labram_make_request(struct request_queue *q, struct bio *bio)
{
	struct bio_vec bvec;
	struct bvec_iter iter;
	sector_t sector = bio->bi_iter.bi_sector;
	unsigned int op = bio_op(bio);
	u8 *mem = labram_data;

	/* 内存盘没有易失写缓存，FLUSH 直接成功即可。 */
	if (op == REQ_OP_FLUSH) {
		bio_endio(bio);
		return BLK_QC_T_NONE;
	}
	if (op != REQ_OP_READ && op != REQ_OP_WRITE)
		goto io_error;
	if (bio_end_sector(bio) > get_capacity(bio->bi_disk))
		goto io_error;

	spin_lock(&labram_lock);
	bio_for_each_segment(bvec, bio, iter) {
		unsigned int len = bvec.bv_len;
		size_t off = (size_t)sector << SECTOR_SHIFT;
		void *kaddr;

		if (off > LABRAM_SIZE || len > LABRAM_SIZE - off) {
			spin_unlock(&labram_lock);
			goto io_error;
		}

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

	bio_endio(bio);
	return BLK_QC_T_NONE;

io_error:
	bio_io_error(bio);
	return BLK_QC_T_NONE;
}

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

	labram_queue = blk_alloc_queue(GFP_KERNEL);
	if (!labram_queue) {
		ret = -ENOMEM;
		goto err_unregister;
	}

	blk_queue_make_request(labram_queue, labram_make_request);
	blk_queue_max_hw_sectors(labram_queue, 1024);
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

	pr_info("labram: loaded, %u MiB, major=%d, /dev/%s\n",
		(unsigned int)(LABRAM_SIZE >> 20), labram_major, LABRAM_NAME);
	return 0;

err_queue:
	blk_cleanup_queue(labram_queue);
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
	put_disk(labram_disk);
	blk_cleanup_queue(labram_queue);
	unregister_blkdev(labram_major, LABRAM_NAME);
	vfree(labram_data);
	labram_data = NULL;
	pr_info("labram: unloaded\n");
}

module_init(labram_init);
module_exit(labram_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("lilianglong");
MODULE_DESCRIPTION("A minimal 16 MiB memory-backed block device for Linux 4.19");