#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/of.h>

static int lab_probe(struct platform_device *pdev)
{
struct device *dev = &pdev->dev;
const char *s;
u32 magic;

if (!of_property_read_string(dev->of_node, "greeting", &s))
dev_info(dev, "greeting = %s\n", s);
if (!of_property_read_u32(dev->of_node, "magic-number", &magic))
dev_info(dev, "magic = 0x%x\n", magic);

dev_info(dev, "probe ok, node = %pOF\n", dev->of_node);
return 0;
}

static int lab_remove(struct platform_device *pdev)
{
dev_info(&pdev->dev, "removed\n");
return 0;
}

static const struct of_device_id lab_of_match[] = {
{ .compatible = "lubancat,lab-hello" },
{ }
};
MODULE_DEVICE_TABLE(of, lab_of_match);

static struct platform_driver lab_driver = {
.probe  = lab_probe,
.remove = lab_remove,
.driver = {
.name = "lab-hello",
.of_match_table = lab_of_match,
},
};
module_platform_driver(lab_driver);

MODULE_LICENSE("GPL");
