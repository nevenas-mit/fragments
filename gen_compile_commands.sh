#!/bin/bash

# This script generates compile_commands.json file for clangd

# To compile the module for the current kernel, use the following line
# LINUX_SRC_DIR = /lib/modules/$(shell uname -r)/build
# To compile the module for a specific kernel, use the following line
LINUX_SRC_DIR=../../infra/linux

# Check if `bear` is installed
if ! command -v bear &> /dev/null
then
    echo "bear could not be found"
    echo "Please install bear and try again"
    exit
fi

# Run bear with module build command
make clean
#bear -- make fragm_kmod
bear --append -- make fragm_user
# bear -- make -C <kernel_src_dir> M=$PWD