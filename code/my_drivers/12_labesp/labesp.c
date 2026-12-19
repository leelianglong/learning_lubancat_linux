// SPDX-License-Identifier: GPL-2.0
/*
 * labesp - serdev client demo for ESP-01S (UART3 on LubanCat-2N)
 *
 * 设备树子节点：compatible = "lubancat,labesp"
 * 导出 /dev/labesp：write 送 AT 指令，read 收 ESP 的响应（原始字节流）
 */
#include <linux/module.h>
#include <linux/serdev.h>
#include <linux/of.h>
#include <linux/miscdevice.h>
#include <linux/fs.h>
#include <linux/uaccess.h>
#include <linux/slab.h>
#include <linux/mutex.h>
#include <linux/spinlock.h>
#include <linux/kfifo.h>
#include <linux/wait.h>
#include <linux/jiffies.h>

#define LABESP_NAME		"labesp"
#define LABESP_BAUD		115200
#define LABESP_FIFO_SIZE	4096
#define LABESP_WRITE_MAX	256
#define LABESP_TX_TIMEOUT	msecs_to_jiffies(1000)

struct labesp {
	struct serdev_device	*serdev;
	struct miscdevice	mdev;
	struct kfifo		rx;
	spinlock_t		rx_lock;	/* 保护 kfifo 的写端 */
	wait_queue_head_t	rq;		/* 有数据时唤醒 read */
	struct mutex		read_lock;	/* 一次只允许一个 read */
	struct mutex		write_lock;	/* 串行化用户 write */
	unsigned int		baud;		/* 实际设置到的波特率 */
};

/* serdev 的接收回调：字节流，可能不带 \0、也不保证一条一条来；可以睡眠 */
static int labesp_receive_buf(struct serdev_device *serdev,
			      const unsigned char *data, size_t count)
{
	struct labesp *lab = serdev_device_get_drvdata(serdev);
	unsigned long flags;
	unsigned int copied;

	spin_lock_irqsave(&lab->rx_lock, flags);
	copied = kfifo_in(&lab->rx, data, count);
	spin_unlock_irqrestore(&lab->rx_lock, flags);

	if (copied)
		wake_up_interruptible(&lab->rq);

	return copied;
}

static const struct serdev_device_ops labesp_ops = {
	.receive_buf  = labesp_receive_buf,
	.write_wakeup = serdev_device_write_wakeup,
};

static ssize_t labesp_read(struct file *f, char __user *ubuf,
			   size_t count, loff_t *ppos)
{
	struct labesp *lab = container_of(f->private_data, struct labesp, mdev);
	unsigned int copied = 0;
	int ret;

	if (!count)
		return 0;
	if (count > LABESP_FIFO_SIZE)
		count = LABESP_FIFO_SIZE;

	if (mutex_lock_interruptible(&lab->read_lock))
		return -ERESTARTSYS;

	if (kfifo_is_empty(&lab->rx)) {
		if (f->f_flags & O_NONBLOCK) {
			mutex_unlock(&lab->read_lock);
			return -EAGAIN;
		}
		ret = wait_event_interruptible(lab->rq,
					       !kfifo_is_empty(&lab->rx));
		if (ret) {
			mutex_unlock(&lab->read_lock);
			return ret;
		}
	}

	ret = kfifo_to_user(&lab->rx, ubuf, count, &copied);
	mutex_unlock(&lab->read_lock);
	if (ret)
		return ret;
	return copied;
}

static ssize_t labesp_write(struct file *f, const char __user *ubuf,
			    size_t count, loff_t *ppos)
{
	struct labesp *lab = container_of(f->private_data, struct labesp, mdev);
	unsigned char kbuf[LABESP_WRITE_MAX];
	size_t n;
	int ret;

	if (!count)
		return 0;

	n = min(count, (size_t)sizeof(kbuf));
	if (copy_from_user(kbuf, ubuf, n))
		return -EFAULT;

	if (mutex_lock_interruptible(&lab->write_lock))
		return -ERESTARTSYS;

	/* 必须设 .write_wakeup：serdev_device_write() 带超时时会检查它 */
	ret = serdev_device_write(lab->serdev, kbuf, n, LABESP_TX_TIMEOUT);
	mutex_unlock(&lab->write_lock);
	if (ret < 0) {
		dev_err(&lab->serdev->dev, "serdev_device_write failed: %d\n", ret);
		return ret;
	}
	return n;
}

static const struct file_operations labesp_fops = {
	.owner  = THIS_MODULE,
	.read   = labesp_read,
	.write  = labesp_write,
	.llseek = no_llseek,
};

static int labesp_probe(struct serdev_device *serdev)
{
	struct device *dev = &serdev->dev;
	struct labesp *lab;
	int ret;

	lab = devm_kzalloc(dev, sizeof(*lab), GFP_KERNEL);
	if (!lab)
		return -ENOMEM;

	lab->serdev = serdev;
	spin_lock_init(&lab->rx_lock);
	mutex_init(&lab->read_lock);
	mutex_init(&lab->write_lock);
	init_waitqueue_head(&lab->rq);

	ret = kfifo_alloc(&lab->rx, LABESP_FIFO_SIZE, GFP_KERNEL);
	if (ret) {
		dev_err(dev, "kfifo_alloc failed: %d\n", ret);
		return ret;
	}

	/* 先准备好回调和私有数据，再 open：open 之后就可能收到字节 */
	serdev_device_set_drvdata(serdev, lab);
	serdev_device_set_client_ops(serdev, &labesp_ops);

	ret = serdev_device_open(serdev);
	if (ret) {
		dev_err(dev, "serdev_device_open failed: %d\n", ret);
		goto err_free_fifo;
	}

	/* 4.19 的 ttyport_open() 默认打开 CRTSCTS；本接线没接 RTS/CTS */
	serdev_device_set_flow_control(serdev, false);
	lab->baud = serdev_device_set_baudrate(serdev, LABESP_BAUD);
	if (lab->baud != LABESP_BAUD)
		dev_warn(dev, "set baudrate %u, wanted %u\n",
			 lab->baud, LABESP_BAUD);

	lab->mdev.minor = MISC_DYNAMIC_MINOR;
	lab->mdev.name  = LABESP_NAME;
	lab->mdev.fops  = &labesp_fops;
	lab->mdev.mode  = 0666;

	ret = misc_register(&lab->mdev);
	if (ret) {
		dev_err(dev, "misc_register failed: %d\n", ret);
		goto err_close;
	}

	dev_info(dev, "labesp probe ok: baud=%u, /dev/%s ready\n",
		 lab->baud, LABESP_NAME);
	return 0;

err_close:
	serdev_device_close(serdev);
err_free_fifo:
	kfifo_free(&lab->rx);
	return ret;
}

static void labesp_remove(struct serdev_device *serdev)
{
	struct labesp *lab = serdev_device_get_drvdata(serdev);

	misc_deregister(&lab->mdev);
	serdev_device_close(serdev);
	kfifo_free(&lab->rx);
	dev_info(&serdev->dev, "labesp removed\n");
}

static const struct of_device_id labesp_of_match[] = {
	{ .compatible = "lubancat,labesp" },
	{ }
};
MODULE_DEVICE_TABLE(of, labesp_of_match);

static struct serdev_device_driver labesp_driver = {
	.driver = {
		.name		= LABESP_NAME,
		.of_match_table	= labesp_of_match,
	},
	.probe	= labesp_probe,
	.remove	= labesp_remove,
};
module_serdev_device_driver(labesp_driver);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("serdev client demo: ESP-01S AT over UART3 (LubanCat-2N)");