// SPDX-License-Identifier: GPL-2.0
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/of.h>
#include <linux/gpio/consumer.h>
#include <linux/interrupt.h>
#include <linux/delay.h>

#define LABKEY_DEBOUNCE_MS 20

struct labkey {
    struct device* dev;
    struct gpio_desc* key;
    int irq;
    atomic_t press_count;
    unsigned long last_press;      /* jiffies，新增 */
};

static ssize_t press_count_show(struct device *dev, struct device_attribute* addr, char* buf) {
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

/* 线程化下半部：可以睡眠，所以能直接 msleep 消抖 */
static irqreturn_t labkey_thread(int irq, void *data)
{
	struct labkey *k = data;
	int i, stable_high = 0;

	/* ① 先等抖动过去 */
	msleep(LABKEY_DEBOUNCE_MS);

	/* ② 仍为低才认按下 */
	if (gpiod_get_value(k->key) != 0)
		return IRQ_HANDLED;

	/* ③ 锁定期：抑制极短间隔的重复 */
	if (time_before(jiffies, k->last_press + msecs_to_jiffies(300)))
		return IRQ_HANDLED;
	k->last_press = jiffies;

	atomic_inc(&k->press_count);
	dev_info(k->dev, "key pressed, count=%d\n",
		 atomic_read(&k->press_count));

	/* ④ 等"稳定松开"：连续 5 次采样（50 ms）都是高才算真的松开 */
	for (i = 0; i < 400; i++) {          /* 最多等 4 秒 */
		if (gpiod_get_value(k->key))
			stable_high++;
		else
			stable_high = 0;        /* 又碰到低电平，重新计数 */

		if (stable_high >= 5)
			break;
		msleep(10);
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

	platform_set_drvdata(pdev, k);

	/* 上半部传 NULL，处理全部放线程；ONESHOT 防止线程执行期间重入 */
	ret = devm_request_threaded_irq(dev, k->irq, NULL, labkey_thread,
					IRQF_TRIGGER_FALLING | IRQF_ONESHOT,
					"lab-key", k);
	if (ret) {
		dev_err(dev, "request_threaded_irq failed: %d\n", ret);
		return ret;
	}

	ret = devm_device_add_group(dev, &labkey_group);
	if (ret)
		return ret;

	dev_info(dev, "probe ok: gpio%d irq=%d\n",
		 desc_to_gpio(k->key), k->irq);
	return 0;
}

static int labkey_remove(struct platform_device *pdev)
{
	struct labkey *k = platform_get_drvdata(pdev);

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
MODULE_DESCRIPTION("platform driver demo: gpio key with threaded irq");