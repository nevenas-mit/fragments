# To compile the module for the current kernel, use the following line
KERNEL_SRC_DIR = /lib/modules/$(shell uname -r)/build
# To compile the module for a specific kernel, use the following line
# KERNEL_SRC_DIR = /home/hilbert/infra/linux/

obj-m += fragm_kmod.o
fragm_kmod-objs := fragm.o fragm_utils.o fragm_procfs.o

all: fragm_kmod fragm_user

fragm_kmod: fragm.c fragm_utils.c
	make -C $(KERNEL_SRC_DIR) M=$(PWD) modules

fragm_user: fragm_user.c
	gcc -Wall -o fragm_user fragm_user.c

clean:
	mv compile_commands.json compile_commands.json.bak
	make -C $(KERNEL_SRC_DIR) M=$(PWD) clean
	rm -f fragm_user
	mv compile_commands.json.bak compile_commands.json
