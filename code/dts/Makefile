# 阶段 2 的 overlay 源文件编译入口
# 用法：make / make lab_gpio.dtbo / make clean
KERNEL ?= $(HOME)/lubancat/kernel
DTC    ?= dtc
CPP    ?= cpp

# 不含 #include 的（一条命令就能编）
PLAIN    := merge.dts lab_hello.dts lab_i2c3.dts lab_dev.dts
# 含 #include <dt-bindings/...> 的（必须先过 cpp）
WITH_CPP := lab_gpio.dts

all: $(PLAIN:.dts=.dtbo) $(WITH_CPP:.dts=.dtbo)

%.dtbo: %.dts
$(DTC) -@ -I dts -O dtb -o $@ $<

lab_gpio.dtbo: lab_gpio.dts
$(CPP) -nostdinc -I $(KERNEL)/scripts/dtc/include-prefixes -undef -D__DTS__ \
      -x assembler-with-cpp -o /tmp/lab_gpio.pre.dts $<
$(DTC) -@ -I dts -O dtb -o $@ /tmp/lab_gpio.pre.dts

clean:
rm -f *.dtbo /tmp/*.pre.dts

.PHONY: all clean
