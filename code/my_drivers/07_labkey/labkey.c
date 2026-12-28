// SPDX-License-Identifier: GPL-2.0
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/of.h>
#include <linux/gpio/consumer.h>
#include <linux/interrupt.h>
#include <linux/delay.h>
#include <linux/jiffies.h>
#include <linux/miscdevice.h>
#include <linux/fs.h>
#include <linux/uaccess.h>
#include <linux/wait.h>
#include <linux/poll.h>
#include <linux/signal.h>
#include <linux/input.h>
#include <linux/debugfs.h>


#define LABKEY_DEBOUNCE_MS 20
#define LABKEY_LOCKOUT_MS 300
#define LABKEY_RELEASE_MS 50

struct labkey {
    struct device* dev;
    struct gpio_desc* key;
    int irq;
    atomic_t press_count;
    unsigned long last_event;      /* jiffies，新增 */

	/* 2.6 新增：字符设备与事件通知 */
	struct miscdevice mdev;
	wait_queue_head_t wq;
	atomic_t event_seq;            /* 每按一次 +1 */
	atomic_t read_seq;             /* 用户已读到的序号 */
	struct fasync_struct *fasync;

	/* input 子系统注册 */
	struct input_dev *input;
	unsigned int keycode;
	bool key_down;              /* 当前已上报的稳定状态 */

	/* DebugFS 调试题 */
	struct dentry *debug_dir;
	atomic_t irq_count;       /* 进入 labkey_thread 的次数 */
};

/* ---------- sysfs：press_count ---------- */

static ssize_t press_count_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct labkey *k = dev_get_drvdata(dev);

	return scnprintf(buf, PAGE_SIZE, "%d\n", atomic_read(&k->press_count));
}
static DEVICE_ATTR_RO(press_count);

static struct attribute *labkey_attrs[] = {
	&dev_attr_press_count.attr,
	NULL,
};
static const struct attribute_group labkey_group = {
	.attrs = labkey_attrs,
};


/* ---------- 字符设备：read / poll / fasync ---------- */

static bool labkey_has_event(struct labkey *k)
{
	return atomic_read(&k->event_seq) != atomic_read(&k->read_seq);
}

static int labkey_open(struct inode *inode, struct file *fp)
{
	struct labkey *k = container_of(fp->private_data, struct labkey, mdev);

	/* 打开时把"已读序号"对齐到当前事件，避免立刻读到旧事件 */
	atomic_set(&k->read_seq, atomic_read(&k->event_seq));
	return 0;
}

static ssize_t labkey_read(struct file *fp, char __user *buf,
			   size_t len, loff_t *off)
{
	struct labkey *k = container_of(fp->private_data, struct labkey, mdev);
	char out[32];
	unsigned int seq;
	int n;

	if (len < 2)
		return -EINVAL;

	if (fp->f_flags & O_NONBLOCK) {
		/* 非阻塞：没事件立刻返回 */
		if (!labkey_has_event(k))
			return -EAGAIN;
	} else {
		/* 阻塞：睡在等待队列上，条件由内核在唤醒前后各检查一次 */
		if (wait_event_interruptible(k->wq, labkey_has_event(k)))
			return -ERESTARTSYS;
	}

	seq = atomic_read(&k->event_seq);
	atomic_set(&k->read_seq, seq);

	n = scnprintf(out, sizeof(out), "count=%u\n", seq);
	if ((size_t)n > len)
		n = len;
	if (copy_to_user(buf, out, n))
		return -EFAULT;

	return n;
}

static __poll_t labkey_poll(struct file *fp, poll_table *wait)
{
	struct labkey *k = container_of(fp->private_data, struct labkey, mdev);
	__poll_t mask = 0;

	poll_wait(fp, &k->wq, wait);

	if (labkey_has_event(k))
		mask |= EPOLLIN | EPOLLRDNORM;

	return mask;
}

static int labkey_fasync(int fd, struct file *fp, int on)
{
	struct labkey *k = container_of(fp->private_data, struct labkey, mdev);

	return fasync_helper(fd, fp, on, &k->fasync);
}

static int labkey_release(struct inode *inode, struct file *fp)
{
	/* 清理 fasync 链表，漏了会在卸载时炸 */
	return labkey_fasync(-1, fp, 0);
}

static const struct file_operations labkey_fops = {
	.owner   = THIS_MODULE,
	.open    = labkey_open,
	.read    = labkey_read,
	.poll    = labkey_poll,
	.fasync  = labkey_fasync,
	.release = labkey_release,
	.llseek  = no_llseek,
};

/* ---------- 中断：消抖 + 计数 + 通知 ---------- */
/* 线程化下半部：可以睡眠，所以能直接 msleep 消抖 */
static irqreturn_t labkey_thread(int irq, void *data)
{
	struct labkey *k = data;
	bool pressed;

	atomic_inc(&k->irq_count);

	/* 等抖动结束再采样；线程上下文可睡眠 */
	msleep(LABKEY_DEBOUNCE_MS);

	pressed = gpiod_get_value(k->key);
	if (pressed == k->key_down)
		return IRQ_HANDLED;     /* 同状态边沿，忽略 */

	/* 任意一次被接受的按下/松开后，短时间内忽略新的边沿 */
	if (time_before(jiffies, k->last_event +
				msecs_to_jiffies(LABKEY_LOCKOUT_MS)))
		return IRQ_HANDLED;
	k->last_event = jiffies;
	k->key_down = pressed;

	if (pressed) {
		atomic_inc(&k->press_count);
		dev_info(k->dev, "key pressed, count=%d\n",
			 atomic_read(&k->press_count));

		input_report_key(k->input, k->keycode, 1);
		input_sync(k->input);

		/* 旧的字符设备通知，保留作回归对照 */
		atomic_inc(&k->event_seq);
		wake_up_interruptible(&k->wq);
		kill_fasync(&k->fasync, SIGIO, POLL_IN);
	} else {
		input_report_key(k->input, k->keycode, 0);
		input_sync(k->input);
		dev_info(k->dev, "key released\n");
	}

	return IRQ_HANDLED;
}

static int labkey_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct labkey *k;
	int ret;

	k = devm_kzalloc(dev, sizeof(*k), GFP_KERNEL);
	if (!k)
		return -ENOMEM;

	k->dev = dev;
	atomic_set(&k->press_count, 0);
	atomic_set(&k->event_seq, 0);
	atomic_set(&k->read_seq, 0);
	atomic_set(&k->irq_count, 0);
	init_waitqueue_head(&k->wq);

	k->key = devm_gpiod_get(dev, "key", GPIOD_IN);
	if (IS_ERR(k->key)) {
		ret = PTR_ERR(k->key);
		dev_err(dev, "get key gpio failed: %d\n", ret);
		return ret;
	}

	k->irq = gpiod_to_irq(k->key);
	if (k->irq < 0) {
		dev_err(dev, "gpiod_to_irq failed: %d\n", k->irq);
		return k->irq;
	}

	k->keycode = KEY_ENTER;
	ret = of_property_read_u32(dev->of_node, "linux,code", &k->keycode);
	if (ret)
		dev_warn(dev, "linux,code missing: %d; use KEY_ENTER\n", ret);

	k->input = devm_input_allocate_device(dev);
	if (!k->input) {
		dev_err(dev, "input_allocate_device failed\n");
		return -ENOMEM;
	}
	k->input->name = "lubancat-labkey";
	k->input->phys = "labkey/input0";
	k->input->id.bustype = BUS_HOST;
	input_set_capability(k->input, EV_KEY, k->keycode);

	ret = input_register_device(k->input);
	if (ret) {
		dev_err(dev, "input_register_device failed: %d\n", ret);
		return ret;
	}

	platform_set_drvdata(pdev, k);

	/* 上半部传 NULL，处理全部放线程；ONESHOT 防止线程执行期间重入 */
	ret = devm_request_threaded_irq(dev, k->irq, NULL, labkey_thread,
						IRQF_TRIGGER_FALLING | IRQF_TRIGGER_RISING |
						IRQF_ONESHOT, "lab-key", k);
	if (ret) {
		dev_err(dev, "request_threaded_irq failed: %d\n", ret);
		return ret;
	}

	/* 字符设备 */
	k->mdev.minor = MISC_DYNAMIC_MINOR;
	k->mdev.name  = "labkey";
	k->mdev.fops  = &labkey_fops;
	k->mdev.mode  = 0666;

	ret = misc_register(&k->mdev);
	if (ret) {
		dev_err(dev, "misc_register failed: %d\n", ret);
		return ret;
	}

	ret = devm_device_add_group(dev, &labkey_group);
	if (ret) {
		dev_err(dev, "add sysfs group failed: %d\n", ret);
		misc_deregister(&k->mdev);
		return ret;
	}

	k->debug_dir = debugfs_create_dir("labkey", NULL);
	if (IS_ERR_OR_NULL(k->debug_dir)) {
		dev_warn(dev, "debugfs directory unavailable; continuing without it\n");
		k->debug_dir = NULL;
	} else {
		debugfs_create_atomic_t("irq_count", 0444, k->debug_dir, &k->irq_count);
		debugfs_create_atomic_t("press_count", 0444, k->debug_dir, &k->press_count);
		debugfs_create_u32("keycode", 0444, k->debug_dir, &k->keycode);
		debugfs_create_bool("key_down", 0444, k->debug_dir, &k->key_down);
	}

	dev_info(dev, "probe ok: gpio%d irq=%d dev=/dev/%s\n",
		 desc_to_gpio(k->key), k->irq, k->mdev.name);
	return 0;
}

static int labkey_remove(struct platform_device *pdev)
{
	struct labkey *k = platform_get_drvdata(pdev);

	if (k->debug_dir)
		debugfs_remove_recursive(k->debug_dir);
	misc_deregister(&k->mdev);
	dev_info(&pdev->dev, "removed, total=%d\n",
		 atomic_read(&k->press_count));
	return 0;
}

static const struct of_device_id labkey_of_match[] = {
	{ .compatible = "lubancat,lab-key" },
	{ }
};
MODULE_DEVICE_TABLE(of, labkey_of_match);

static struct platform_driver labkey_driver = {
	.probe  = labkey_probe,
	.remove = labkey_remove,
	.driver = {
		.name           = "labkey",
		.of_match_table = labkey_of_match,
	},
};
module_platform_driver(labkey_driver);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("platform driver demo: gpio key with threaded irq + poll/fasync");