#include <stdio.h>
#include <string.h>
#include "spdk/stdinc.h"

#include "spdk/bdev_module.h"

#include "bdev_dflash.h"


struct dflash_bdev_io
{
	TAILQ_ENTRY(dflash_bdev_io) link;
};

struct dflash_bdev
{
	struct spdk_bdev bdev;
	TAILQ_ENTRY(dflash_bdev) tailq;
};

struct dflash_io_channel
{
	struct spdk_poller* poller;
	TAILQ_HEAD(, dflash_bdev_io) io;
};

static TAILQ_HEAD(, dflash_bdev) g_dflash_bdev_head = TAILQ_HEAD_INITIALIZER(g_dflash_bdev_head);
static void* g_dflash_read_buf = NULL;


static int dflash_io_poll(void* arg)
{
	struct dflash_io_channel* ch = arg;
	TAILQ_HEAD(, dflash_bdev_io) io;
	struct dflash_bdev_io *dflash_io = NULL;

	TAILQ_INIT(&io);
	TAILQ_SWAP(&ch->io, &io, dflash_bdev_io, link);

	if (TAILQ_EMPTY(&io))
	{
		return SPDK_POLLER_IDLE;
	}

	while (!TAILQ_EMPTY(&io))
	{
		dflash_io = TAILQ_FIRST(&io);
		TAILQ_REMOVE(&io, dflash_io, link);
		spdk_bdev_io_complete(spdk_bdev_io_from_ctx(dflash_io),
				SPDK_BDEV_IO_STATUS_SUCCESS);
	}

	return SPDK_POLLER_BUSY;
}

static int dflash_bdev_ioch_create_cb(void* io_device, void* ctx_buf)
{
	struct dflash_io_channel* ch = ctx_buf;

	TAILQ_INIT(&ch->io);
	ch->poller = SPDK_POLLER_REGISTER(dflash_io_poll, ch, 0);

	return 0;
}

static void dflash_bdev_ioch_delete_cb(void* io_device, void* ctx_buf)
{
	struct dflash_io_channel* ch = ctx_buf;

	spdk_poller_unregister(&ch->poller);
}

static int bdev_dflash_initialize(void)
{
	g_dflash_read_buf = spdk_zmalloc(SPDK_BDEV_LARGE_BUF_MAX_SIZE, 0, NULL,
			SPDK_ENV_NUMA_ID_ANY, SPDK_MALLOC_DMA);
	if (!g_dflash_read_buf)
		return -1;

	/* Use the global tailq as unique address for the "io device" */
	spdk_io_device_register(
			&g_dflash_bdev_head,
			dflash_bdev_ioch_create_cb, dflash_bdev_ioch_delete_cb,
			sizeof(struct dflash_io_channel), "dflash_bdev");

	return 0;
}

static void _bdev_dflash_finish_cb(void* arg)
{
	spdk_free(g_dflash_read_buf);
	spdk_bdev_module_fini_done();
}

static void bdev_dflash_finish(void)
{
	if (!g_dflash_read_buf)
	{
		spdk_bdev_module_fini_done();
		return;
	}

	spdk_io_device_unregister(&g_dflash_bdev_head, _bdev_dflash_finish_cb);
}

static int bdev_dflash_get_ctx_size(void)
{
	return sizeof(struct dflash_bdev_io);
}

static struct spdk_bdev_module dflash_if = {
	.name = "dflash",
	.module_init = bdev_dflash_initialize,
	.module_fini = bdev_dflash_finish,
	.async_fini = true,
	.get_ctx_size = bdev_dflash_get_ctx_size
};

SPDK_BDEV_MODULE_REGISTER(dflash, &dflash_if);


static int bdev_dflash_destruct(void* ctx)
{
	struct dflash_bdev* bdev = ctx;

	TAILQ_REMOVE(&g_dflash_bdev_head, bdev, tailq);
	free(bdev->bdev.name);
	free(bdev);

	return 0;
}

static void bdev_dflash_submit_request(struct spdk_io_channel* _ch,
		struct spdk_bdev_io* bdev_io)
{
	struct dflash_bdev_io* dflash_io = (struct dflash_bdev_io*) bdev_io->driver_ctx;
	struct dflash_io_channel* ch = spdk_io_channel_get_ctx(_ch);
	//struct spdk_bdev* bdev = bdev_io->bdev;

	switch (bdev_io->type)
	{
	case SPDK_BDEV_IO_TYPE_READ:
		if (bdev_io->u.bdev.iovs[0].iov_base == NULL)
		{
			if (bdev_io->u.bdev.iovcnt != 1)
			{
				spdk_bdev_io_complete(bdev_io, SPDK_BDEV_IO_STATUS_FAILED);
				return;
			}

			if (spdk_likely(bdev_io->u.bdev.num_blocks * bdev_io->bdev->blocklen <=
						SPDK_BDEV_LARGE_BUF_MAX_SIZE))
			{
				bdev_io->u.bdev.iovs[0].iov_base = g_dflash_read_buf;
				bdev_io->u.bdev.iovs[0].iov_len = bdev_io->u.bdev.num_blocks * bdev_io->bdev->blocklen;
			}
			else
			{
				SPDK_ERRLOG("Read IO size too large\n");
				spdk_bdev_io_complete(bdev_io, SPDK_BDEV_IO_STATUS_FAILED);
			}
		}
		TAILQ_INSERT_TAIL(&ch->io, dflash_io, link);
		break;

	case SPDK_BDEV_IO_TYPE_WRITE:
		TAILQ_INSERT_TAIL(&ch->io, dflash_io, link);
		break;

	default:
		spdk_bdev_io_complete(bdev_io, SPDK_BDEV_IO_STATUS_FAILED);
		break;
	}
}

static bool bdev_dflash_io_type_supported(void* ctx, enum spdk_bdev_io_type io_type)
{
	switch (io_type)
	{
		case SPDK_BDEV_IO_TYPE_READ:
		case SPDK_BDEV_IO_TYPE_WRITE:
			return true;
		case SPDK_BDEV_IO_TYPE_WRITE_ZEROES:
		case SPDK_BDEV_IO_TYPE_RESET:
		case SPDK_BDEV_IO_TYPE_ABORT:
		case SPDK_BDEV_IO_TYPE_FLUSH:
		case SPDK_BDEV_IO_TYPE_UNMAP:
		default:
			return false;
	}
}

static struct spdk_io_channel* bdev_dflash_get_io_channel(void* ctx)
{
	return spdk_get_io_channel(&g_dflash_bdev_head);
}

static const struct spdk_bdev_fn_table dflash_fn_table = {
	.destruct = bdev_dflash_destruct,
	.submit_request = bdev_dflash_submit_request,
	.io_type_supported = bdev_dflash_io_type_supported,
	.get_io_channel = bdev_dflash_get_io_channel
};


int bdev_dflash_create(struct spdk_bdev** bdev,
		const struct dflash_bdev_opts* opts)
{
	struct dflash_bdev* dflash_disk = NULL;
	int rc = 0;

	if (!opts || !opts->name || strlen(opts->name) == 0 || opts->num_blocks == 0)
	{
		SPDK_ERRLOG("Invalid options provided to dflash bdev.\n");
		return -EINVAL;
	}

	dflash_disk = calloc(1, sizeof(*dflash_disk));
	if (!dflash_disk)
	{
		SPDK_ERRLOG("failed to allocate dflash_disk structure\n");
		return -ENOMEM;
	}

	dflash_disk->bdev.name = strdup(opts->name);
	if (!dflash_disk->bdev.name)
	{
		free(dflash_disk);
		SPDK_ERRLOG("failed to allocate dflash_disk name\n");
		return -ENOMEM;
	}
	dflash_disk->bdev.product_name = "dflash disk";

	dflash_disk->bdev.write_cache = 0;
	dflash_disk->bdev.blocklen = DFLASH_BLOCK_SIZE;
	dflash_disk->bdev.blockcnt = opts->num_blocks;

	dflash_disk->bdev.ctxt = dflash_disk;
	dflash_disk->bdev.fn_table = &dflash_fn_table;
	dflash_disk->bdev.module = &dflash_if;

	rc = spdk_bdev_register(&dflash_disk->bdev);
	if (rc != 0)
	{
		free(dflash_disk->bdev.name);
		free(dflash_disk);
		return rc;
	}

	*bdev = &(dflash_disk->bdev);

	TAILQ_INSERT_TAIL(&g_dflash_bdev_head, dflash_disk, tailq);

	return rc;
}

void bdev_dflash_delete(const char* bdev_name,
		spdk_delete_dflash_complete cb_fn, void* cb_arg)
{
	int rc = spdk_bdev_unregister_by_name(bdev_name, &dflash_if, cb_fn, cb_arg);
	if (rc != 0)
		cb_fn(cb_arg, rc);
}
