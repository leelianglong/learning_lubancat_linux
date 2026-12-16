// SPDX-License-Identifier: GPL-2.0
/*
 * DHT11 单总线温湿度传感器：platform + gpiod + IIO
 * dts: compatible = "lubancat,lab-dht11"; gpios = <&gpio3 RK_PB0 GPIO_ACTIVE_HIGH>;
 * 读数: /sys/bus/iio/devices/iio:deviceN/in_temp_input         (m°C)
 *       /sys/bus/iio/devices/iio:deviceN/in_humidityrelative_input (m%RH)
 */
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/of.h>
#include <linux/gpio/consumer.h>
#include <linux/delay.h>
#include <linux/ktime.h>
#include <linux/mutex.h>
#include <linux/slab.h>
#include <linux/iio/iio.h>

#define DHT11_INTERVAL_NS	1000000000LL	/* DHT11 两次采样至少间隔 1s */
#define DHT11_BIT_1_US		40		/* 高电平 > 40us 判为 1 */

struct dht11 {
	struct device		*dev;
	struct gpio_desc	*data;
	struct mutex		lock;
	ktime_t			last;
	u32			temp;		/* 毫摄氏度 */
	u32			humi;		/* 毫百分比 */
	bool			valid;
};

/* 等电平到 level；超时返回 -ETIMEDOUT */
static int dht11_wait_level(struct dht11 *d, int level, u32 timeout_us)
{
	ktime_t start = ktime_get();

	while (gpiod_get_value(d->data) != level) {
		if (ktime_to_us(ktime_sub(ktime_get(), start)) > timeout_us)
			return -ETIMEDOUT;
	}
	return 0;
}

/* 读一次：返回 0 成功，buf 为 5 字节原始数据（已校验） */
static int dht11_read_once(struct dht11 *d, u8 *buf)
{
	unsigned long flags;
	u32 dur;
	int i, ret = -ETIMEDOUT;

	memset(buf, 0, 5);

	/* 主机发起：拉低 >= 18ms 后释放 */
	gpiod_direction_output(d->data, 0);
	msleep(20);

	local_irq_save(flags);
	gpiod_direction_input(d->data);

	/* 传感器应答：低 80us + 高 80us，然后进入第 0 bit 的 50us 低 */
	if (dht11_wait_level(d, 0, 300))
		goto out;
	if (dht11_wait_level(d, 1, 300))
		goto out;
	if (dht11_wait_level(d, 0, 300))
		goto out;

	for (i = 0; i < 40; i++) {
		ktime_t t0;

		/* 当前在 50us 低，等它变高 */
		if (dht11_wait_level(d, 1, 200))
			goto out;

		t0 = ktime_get();
		while (gpiod_get_value(d->data) == 1) {
			if (ktime_to_us(ktime_sub(ktime_get(), t0)) > 200)
				goto out;
		}
		dur = ktime_to_us(ktime_sub(ktime_get(), t0));
		if (dur > DHT11_BIT_1_US)
			buf[i / 8] |= BIT(7 - (i % 8));
	}
	ret = 0;

out:
	local_irq_restore(flags);
	if (ret)
		return ret;

	if ((u8)(buf[0] + buf[1] + buf[2] + buf[3]) != buf[4]) {
		dev_err(d->dev, "checksum fail: %02x %02x %02x %02x %02x\n",
			buf[0], buf[1], buf[2], buf[3], buf[4]);
		return -EIO;
	}

	/* DHT11：buf[1]/buf[3] 恒为 0；按 DHT22 的 0.1 单位解析也能兼容 */
	d->humi = (u32)buf[0] * 1000 + (u32)buf[1] * 100;
	d->temp = (u32)buf[2] * 1000 + (u32)buf[3] * 100;
	dev_info(d->dev, "raw: %02x %02x %02x %02x %02x\n",
		 buf[0], buf[1], buf[2], buf[3], buf[4]);
	return 0;
}

static int dht11_update(struct dht11 *d)
{
	u8 buf[5];
	s64 wait_ns;
	int ret;

	mutex_lock(&d->lock);

	/* 距上次采样不足 1s 时先等够（DHT11 硬性要求） */
	if (ktime_after(d->last, 0) || d->valid) {
		wait_ns = DHT11_INTERVAL_NS -
			  ktime_to_ns(ktime_sub(ktime_get(), d->last));
		if (wait_ns > 0)
			msleep(DIV_ROUND_UP(wait_ns, 1000000));
	}

	ret = dht11_read_once(d, buf);
	d->last = ktime_get();
	if (!ret)
		d->valid = true;

	mutex_unlock(&d->lock);
	return ret;
}

static int dht11_read_raw(struct iio_dev *indio_dev,
			  struct iio_chan_spec const *chan,
			  int *val, int *val2, long mask)
{
	struct dht11 *d = iio_priv(indio_dev);
	int ret;

	if (mask != IIO_CHAN_INFO_PROCESSED)
		return -EINVAL;

	ret = dht11_update(d);
	if (ret)
		return ret;

	switch (chan->type) {
	case IIO_TEMP:
		*val = d->temp;
		break;
	case IIO_HUMIDITYRELATIVE:
		*val = d->humi;
		break;
	default:
		return -EINVAL;
	}
	*val2 = 0;
	return IIO_VAL_INT;
}

static const struct iio_chan_spec dht11_channels[] = {
	{
		.type = IIO_TEMP,
		.info_mask_separate = BIT(IIO_CHAN_INFO_PROCESSED),
	},
	{
		.type = IIO_HUMIDITYRELATIVE,
		.info_mask_separate = BIT(IIO_CHAN_INFO_PROCESSED),
	},
};

static const struct iio_info dht11_iio_info = {
	.read_raw = dht11_read_raw,
};

static int dht11_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct iio_dev *indio_dev;
	struct dht11 *d;
	int ret;

	indio_dev = devm_iio_device_alloc(dev, sizeof(*d));
	if (!indio_dev)
		return -ENOMEM;

	d = iio_priv(indio_dev);
	d->dev = dev;
	mutex_init(&d->lock);

	d->data = devm_gpiod_get(dev, NULL, GPIOD_IN);
	if (IS_ERR(d->data)) {
		dev_err(dev, "get gpio failed: %ld\n", PTR_ERR(d->data));
		return PTR_ERR(d->data);
	}

	indio_dev->name = "lab-dht11";
	indio_dev->modes = INDIO_DIRECT_MODE;
	indio_dev->info = &dht11_iio_info;
	indio_dev->channels = dht11_channels;
	indio_dev->num_channels = ARRAY_SIZE(dht11_channels);

	ret = devm_iio_device_register(dev, indio_dev);
	if (ret) {
		dev_err(dev, "iio register failed: %d\n", ret);
		return ret;
	}

	dev_info(dev, "probe ok: DHT11 on GPIO3_B0 (global 104)\n");
	return 0;
}

static int dht11_remove(struct platform_device *pdev)
{
	dev_info(&pdev->dev, "removed\n");
	return 0;
}

static const struct of_device_id dht11_of_match[] = {
	{ .compatible = "lubancat,lab-dht11" },
	{ }
};
MODULE_DEVICE_TABLE(of, dht11_of_match);

static struct platform_driver dht11_driver = {
	.probe	= dht11_probe,
	.remove	= dht11_remove,
	.driver	= {
		.name		= "lab-dht11",
		.of_match_table	= dht11_of_match,
	},
};
module_platform_driver(dht11_driver);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("DHT11 single-wire humidity/temperature sensor (IIO)");
