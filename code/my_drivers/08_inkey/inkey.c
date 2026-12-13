// SPDX-License-Identifier: GPL-2.0
#include <linux/module.h>
#include <linux/input.h>
#include <linux/device.h>
#include <linux/kernel.h>


static struct input_dev *inkey_dev;
static unsigned long press_count;

/* 写 1 = 按下，写 0 = 抬起 */
static ssize_t press_store(struct device *dev, struct device_attribute *attr,
			   const char *buf, size_t n)
{
	unsigned long val;
	int ret;

	ret = kstrtoul(buf, 0, &val);
	if (ret)
		return ret;

	input_report_key(inkey_dev, KEY_ENTER, val ? 1 : 0);
	input_sync(inkey_dev);		/* 必须：sync 之后事件才交付给 evdev */
	press_count++;
	return n;
}
static DEVICE_ATTR_WO(press);

static ssize_t count_show(struct device *dev, struct device_attribute *attr,
			  char *buf)
{
	return scnprintf(buf, PAGE_SIZE, "%lu\n", press_count);
}
static DEVICE_ATTR_RO(count);

static int __init inkey_init(void)
{
	int ret;

	inkey_dev = input_allocate_device();
	if (!inkey_dev)
		return -ENOMEM;

	inkey_dev->name = "lubancat-inkey";
	inkey_dev->phys = "lubancat/input/inkey0";
	inkey_dev->id.bustype = BUS_VIRTUAL;	/* /proc 里显示 Bus=0006 */
	inkey_dev->id.vendor  = 0x1d6b;
	inkey_dev->id.product = 0x0001;
	inkey_dev->id.version = 0x0100;

	/* 能力声明：没声明的事件类型，input core 会直接丢掉 */
	input_set_capability(inkey_dev, EV_KEY, KEY_A);
	input_set_capability(inkey_dev, EV_KEY, KEY_ENTER);

	ret = input_register_device(inkey_dev);
	if (ret) {
		pr_err("inkey: input_register_device failed: %d\n", ret);
		input_free_device(inkey_dev);
		return ret;
	}

	ret = device_create_file(&inkey_dev->dev, &dev_attr_press);
	if (ret)
		goto err_unreg;
	ret = device_create_file(&inkey_dev->dev, &dev_attr_count);
	if (ret)
		goto err_press;

	pr_info("inkey: registered '%s', now find /dev/input/eventX\n",
		inkey_dev->name);
	return 0;

err_press:
	device_remove_file(&inkey_dev->dev, &dev_attr_press);
err_unreg:
	input_unregister_device(inkey_dev);	/* 内部会 free */
	return ret;
}

static void __exit inkey_exit(void)
{
	device_remove_file(&inkey_dev->dev, &dev_attr_count);
	device_remove_file(&inkey_dev->dev, &dev_attr_press);
	input_unregister_device(inkey_dev);
	pr_info("inkey: unregistered\n");
}

module_init(inkey_init);
module_exit(inkey_exit);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("input subsystem demo: virtual key device");