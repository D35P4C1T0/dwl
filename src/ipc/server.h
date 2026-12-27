#ifndef DWL_IPC_SERVER_H
#define DWL_IPC_SERVER_H

#include "protocol.h"
struct wl_event_loop;
struct json;
/* Return nonzero only to accept a subscription. */
typedef int (*IpcHandler)(const struct ipc_request *, struct json *);

int ipc_start(struct wl_event_loop *loop, const char *display, IpcHandler handle);
void ipc_stop(void);
int ipc_subscribed(void);
void ipc_publish(void);
void ipc_disconnect(void);

#endif
