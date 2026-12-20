# 阶段 2 的 overlay 源文件编译入口
# 用法：cd ~/lubancat-repo/code/dts && make        （编全部）
#       make lab_gpio.dtbo                        （只编一个）
#       make clean
KERNEL ?= $(HOME)/lubancat/kernel
DTC    ?= dtc
CPP    ?= cpp

# 不含 #include 的：一条 dtc 命令就能编
PLAIN    := $(wildcard merge.dts lab_hello.dts lab_i2c3.dts lab_dev.dts lab_esp.dts)
# 含 #include <dt-bindings/...> 的：必须先过 cpp（文件不存在时自动跳过）
WITH_CPP := $(wildcard lab_gpio.dts lab_led.dts lab_key.dts lab_dht11.dts)

# 4.19 的 dts 预处理使用内核 include/arch include/板级 dts 目录；不依赖 dts Makefile 的额外拷贝
CPPFLAGS := -nostdinc -I $(KERNEL)/include -I $(KERNEL)/arch/arm64/include \
            -I $(KERNEL)/arch/arm64/boot/dts -undef -D__DTS__ -x assembler-with-cpp
DTCFLAGS := -@ -I dts -O dtb

all: $(PLAIN:.dts=.dtbo) $(WITH_CPP:.dts=.dtbo)

# 纯 dts：直接编
%.dtbo: %.dts
	$(DTC) $(DTCFLAGS) -o $@ $<

# 带 #include 的：cpp 预处理后再编（静态模式规则，优先级高于上面的隐式规则）
$(WITH_CPP:.dts=.dtbo): %.dtbo: %.dts
	$(CPP) $(CPPFLAGS) -o /tmp/$*.pre.dts $<
	$(DTC) $(DTCFLAGS) -o $@ /tmp/$*.pre.dts

clean:
	rm -f *.dtbo /tmp/*.pre.dts

.PHONY: all clean
