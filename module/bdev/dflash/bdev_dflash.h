#ifndef SPDK_BDEV_DFLASH_H
#define SPDK_BDEV_DFLASH_H

#include "spdk/stdinc.h"


#define DFLASH_BLOCK_SIZE 4096


typedef void (*spdk_delete_dflash_complete)(void* cb_args, int bdeverrno);

struct dflash_bdev_opts {
	char* name;
	uint64_t num_blocks;
};

int bdev_dflash_create(struct spdk_bdev** bdev,
		const struct dflash_bdev_opts* opts);

void bdev_dflash_delete(const char* bdev_name,
		spdk_delete_dflash_complete cb_fn, void* cb_arg);

#endif /* SPDK_BDEV_DFLASH_H */
