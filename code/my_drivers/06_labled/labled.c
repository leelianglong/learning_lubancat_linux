// SPDX-License-Identifier: GPL-2.0
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/platform_device.h>
#include <linux/of.h>
#include <linux/gpio/consumer.h>

struct labled {
    struct gpio_desc *led;
};


static ssize_t led_show(struct device *dev, struct device_attribute *attr, char *buf)
{
    struct labled *labled = dev_get_drvdata(dev);
return scnprintf(buf, PAGE_SIZE, "%d\n", gpiod_get_value(labled->led));
}

static ssize_t led_store(struct device *dev, struct device_attribute *attr, const char *buf, size_t count)
{
    struct labled *labled = dev_get_drvdata(dev);
    unsigned long value;
    if (kstrtoul(buf, 10, &value))
        return -EINVAL;
    gpiod_set_value(labled->led, value);
    return count;
}

static DEVICE_ATTR_RW(led);

static struct attribute *labled_attrs[] = {
    &dev_attr_led.attr,
    NULL,
};
static const struct attribute_group labled_attr_group = {
    .attrs = labled_attrs,
};

static int labled_probe(struct platform_device *pdev)
{
    struct labled *labled;
    struct device *dev = &pdev->dev;
    int ret;

    labled = devm_kzalloc(dev, sizeof(*labled), GFP_KERNEL);
    if (!labled)
        return -ENOMEM;

    labled->led = devm_gpiod_get(dev, "led", GPIOD_OUT_LOW);
    if (IS_ERR(labled->led)) {
        ret = PTR_ERR(labled->led);
        dev_err(dev, "Failed to get LED GPIO\n");
        return ret;
    }

    platform_set_drvdata(pdev, labled);

    ret = sysfs_create_group(&dev->kobj, &labled_attr_group);
    if (ret) {
        dev_err(dev, "Failed to create sysfs group\n"); 
        return ret;
    }

    dev_info(dev, "probed successfully gpio=%d value=%d\n", desc_to_gpio(labled->led), gpiod_get_value(labled->led));
    return 0;
}

static int labled_remove(struct platform_device* pdev) 
{
    struct labled *labled = platform_get_drvdata(pdev);

	gpiod_set_value(labled->led, 0);
	dev_info(&pdev->dev, "removed, led off\n");
	return 0;
}

static const struct of_device_id labled_of_match[] = {
    { .compatible = "lubancat,lab-gpio" },
	{ }
};

MODULE_DEVICE_TABLE(of, labled_of_match);

static struct platform_driver labled_driver = {
	.probe  = labled_probe,
	.remove = labled_remove,
	.driver = {
		.name           = "labled",
		.of_match_table = labled_of_match,
	},
};
module_platform_driver(labled_driver);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("platform driver demo: gpio from device tree");

