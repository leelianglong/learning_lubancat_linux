// SPDX-License-Identifier: GPL-2.0
#include <linux/fs.h>
#include <linux/idr.h>
#include <linux/miscdevice.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/slab.h>
#include <linux/uaccess.h>

#define LABDEV_NAME_LEN 16

struct labdev {
	struct miscdevice mdev;
	char name[LABDEV_NAME_LEN];
	const char *greeting;
	u32 magic;
	int id;
};

static DEFINE_IDA(labdev_ida);

static ssize_t labdev_read(struct file *fp, char __user *buf, size_t len,
			   loff_t *off)
{
	struct labdev *lab =
	    container_of(fp->private_data, struct labdev, mdev);
	char kbuf[128];
	int n;

	n = scnprintf(kbuf, sizeof(kbuf), "greeting=%s magic=0x%x\n",
		      lab->greeting, lab->magic);
	return simple_read_from_buffer(buf, len, off, kbuf, n);
}

static const struct file_operations labdev_fops = {
    .owner = THIS_MODULE,
    .read = labdev_read,
    .llseek = no_llseek,
};

static ssize_t greeting_show(struct device *dev, struct device_attribute *attr,
			     char *buf)
{
	struct labdev *lab = dev_get_drvdata(dev);

	return scnprintf(buf, PAGE_SIZE, "%s\n", lab->greeting);
}
static DEVICE_ATTR_RO(greeting);

static ssize_t magic_show(struct device *dev, struct device_attribute *attr,
			  char *buf)
{
	struct labdev *lab = dev_get_drvdata(dev);

	return scnprintf(buf, PAGE_SIZE, "0x%x\n", lab->magic);
}
static DEVICE_ATTR_RO(magic);

static struct attribute *labdev_attrs[] = {
    &dev_attr_greeting.attr,
    &dev_attr_magic.attr,
    NULL,
};
static const struct attribute_group labdev_group = {
    .attrs = labdev_attrs,
};

static int labdev_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct labdev *lab;
	int ret;

	lab = devm_kzalloc(dev, sizeof(*lab), GFP_KERNEL);
	if (!lab)
		return -ENOMEM;

	if (of_property_read_string(dev->of_node, "greeting", &lab->greeting))
		lab->greeting = "default-greeting";
	if (of_property_read_u32(dev->of_node, "magic-number", &lab->magic))
		lab->magic = 0;

	lab->id = ida_simple_get(&labdev_ida, 0, 0, GFP_KERNEL);
	if (lab->id < 0)
		return lab->id;

	snprintf(lab->name, sizeof(lab->name), "labdev%d", lab->id);

	lab->mdev.minor = MISC_DYNAMIC_MINOR;
	lab->mdev.name = lab->name;
	lab->mdev.fops = &labdev_fops;
	lab->mdev.mode = 0666;

	platform_set_drvdata(pdev, lab);

	ret = misc_register(&lab->mdev);
	if (ret) {
		dev_err(dev, "misc_register failed: %d\n", ret);
		goto err_ida;
	}

	ret = devm_device_add_group(dev, &labdev_group);
	if (ret) {
		dev_err(dev, "add sysfs group failed: %d\n", ret);
		goto err_misc;
	}

	dev_info(dev, "probe ok: node=%pOF id=%d dev=/dev/%s\n", dev->of_node,
		 lab->id, lab->name);
	return 0;

err_misc:
	misc_deregister(&lab->mdev);
err_ida:
	ida_simple_remove(&labdev_ida, lab->id);
	return ret;
}

static int labdev_remove(struct platform_device *pdev)
{
	struct labdev *lab = platform_get_drvdata(pdev);

	misc_deregister(&lab->mdev);
	ida_simple_remove(&labdev_ida, lab->id);
	dev_info(&pdev->dev, "removed: id=%d\n", lab->id);
	return 0;
}

static const struct of_device_id labdev_of_match[] = {
    {.compatible = "lubancat,lab-dev"}, {}};
MODULE_DEVICE_TABLE(of, labdev_of_match);

static struct platform_driver labdev_driver = {
    .probe = labdev_probe,
    .remove = labdev_remove,
    .driver =
	{
	    .name = "labdev",
	    .of_match_table = labdev_of_match,
	},
};
module_platform_driver(labdev_driver);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("platform driver demo: misc device + sysfs attributes");
