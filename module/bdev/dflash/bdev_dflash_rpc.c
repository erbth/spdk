#include "spdk/rpc.h"
#include "spdk/util.h"
#include "spdk/string.h"
#include "spdk/bdev_module.h"

#include "bdev_dflash.h"


static void free_rpc_construct_dflash(struct dflash_bdev_opts* req)
{
	if (req->name)
		free(req->name);
}

static const struct spdk_json_object_decoder rpc_bdev_dflash_create_decoders[] = {
	{"name", offsetof(struct dflash_bdev_opts, name), spdk_json_decode_string},
	{"num_blocks", offsetof(struct dflash_bdev_opts, num_blocks), spdk_json_decode_uint64}
};

static void rpc_bdev_dflash_create(
		struct spdk_jsonrpc_request* request,
		const struct spdk_json_val* params)
{
	struct dflash_bdev_opts req = {};
	struct spdk_json_write_ctx* w = NULL;
	struct spdk_bdev* bdev = NULL;
	int rc = 0;

	if (spdk_json_decode_object(params, rpc_bdev_dflash_create_decoders,
				SPDK_COUNTOF(rpc_bdev_dflash_create_decoders),
				&req))
	{
		SPDK_DEBUGLOG(bdev_dflash, "spdk_json_decode_object failed\n");
		spdk_jsonrpc_send_error_response(request, SPDK_JSONRPC_ERROR_INTERNAL_ERROR,
					"spdk_json_decode_object failed");
		goto cleanup;
	}

	rc = bdev_dflash_create(&bdev, &req);
	if (rc != 0)
	{
		spdk_jsonrpc_send_error_response(request, rc, spdk_strerror(-rc));
		goto cleanup;
	}

	w = spdk_jsonrpc_begin_result(request);
	spdk_json_write_string(w, bdev->name);
	spdk_jsonrpc_end_result(request, w);

cleanup:
	free_rpc_construct_dflash(&req);
}
SPDK_RPC_REGISTER("bdev_dflash_create", rpc_bdev_dflash_create, SPDK_RPC_RUNTIME)


struct rpc_delete_dflash
{
	char* name;
};

static void free_rpc_delete_dflash(struct rpc_delete_dflash* req)
{
	if (req->name)
		free(req->name);
}

static const struct spdk_json_object_decoder rpc_bdev_dflash_delete_decoders[] = {
	{"name", offsetof(struct rpc_delete_dflash, name), spdk_json_decode_string}
};

static void rpc_bdev_dflash_delete_cb(void* cb_arg, int bdeverrno)
{
	struct spdk_jsonrpc_request* request = cb_arg;

	if (bdeverrno == 0)
	{
		spdk_jsonrpc_send_bool_response(request, true);
	}
	else
	{
		spdk_jsonrpc_send_error_response(request,
				bdeverrno, spdk_strerror(-bdeverrno));
	}
}

static void rpc_bdev_dflash_delete(struct spdk_jsonrpc_request* request,
		const struct spdk_json_val* params)
{
	struct rpc_delete_dflash req = {};

	if (spdk_json_decode_object(params, rpc_bdev_dflash_delete_decoders,
				SPDK_COUNTOF(rpc_bdev_dflash_delete_decoders),
				&req))
	{
		spdk_jsonrpc_send_error_response(request, SPDK_JSONRPC_ERROR_INTERNAL_ERROR,
				"spdk_json_decode_object failed");
		goto cleanup;
	}

	bdev_dflash_delete(req.name, rpc_bdev_dflash_delete_cb, request);

cleanup:
	free_rpc_delete_dflash(&req);
}
SPDK_RPC_REGISTER("bdev_dflash_delete", rpc_bdev_dflash_delete, SPDK_RPC_RUNTIME)
