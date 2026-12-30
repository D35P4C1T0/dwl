#ifndef DWL_IPC_PROTOCOL_H
#define DWL_IPC_PROTOCOL_H
#include <stddef.h>
#include <stdint.h>
#include "../actions.h"

#define IPC_REQUEST_MAX 256
#define IPC_BATCH_MAX 8
#define IPC_REPLY_MAX 65536
#define IPC_SOCKET_FMT "%s/dwl-%s.sock"
#define IPC_VERSION "v1"

enum ipc_op {
	IPC_CLIENTS, IPC_OUTPUTS, IPC_TAGS, IPC_BINDINGS, IPC_CAPABILITIES,
	IPC_FOCUS, IPC_SWAP, IPC_SUBSCRIBE, IPC_VIEW, IPC_TOGGLEVIEW, IPC_PREVIOUS, IPC_RELOAD, IPC_CONFIG_SHOW,
	IPC_SETTING, IPC_BATCH, IPC_INSPECT
};
struct ipc_request {
	enum ipc_op op;
	uint64_t id;
	DwlDirection direction;
	uint32_t mask;
	SettingKind kind;
	SettingValue value;
	size_t count;
	SettingAction batch[IPC_BATCH_MAX];
};

int ipc_parse(const char *data, size_t len, struct ipc_request *out);
#endif
