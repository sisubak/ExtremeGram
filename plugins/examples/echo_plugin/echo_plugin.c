#include "plugin_api.h"

#include <stdio.h>
#include <string.h>

static const EGPluginInfo kPluginInfo = {
	.api_version = EG_PLUGIN_API_VERSION,
	.id = "com.extremegram.echo",
	.name = "Echo",
	.version = "1.0.0",
	.author = "ExtremeGram",
	.description = "Replies to /echo with the remaining text.",
};

static const EGHostApi *gApi = 0;
static int gReplies = 0;

EG_PLUGIN_EXPORT const EGPluginInfo *eg_plugin_info(void) {
	return &kPluginInfo;
}

static int StartsWith(const char *text, const char *prefix) {
	const size_t length = strlen(prefix);
	return text && strncmp(text, prefix, length) == 0;
}

EG_PLUGIN_EXPORT int32_t eg_plugin_init(const EGHostApi *api) {
	if (!api || api->struct_size < sizeof(EGHostApi)) {
		return 1;
	}
	gApi = api;
	gReplies = gApi->settings_get_int(gApi->user, "replies", 0);
	gApi->log(gApi->user, EGPluginLogInfo, "Echo plugin initialized");
	gApi->show_toast(gApi->user, "Echo plugin loaded");
	return 0;
}

EG_PLUGIN_EXPORT void eg_plugin_finish(void) {
	if (gApi) {
		gApi->settings_set_int(gApi->user, "replies", gReplies);
		gApi->log(gApi->user, EGPluginLogInfo, "Echo plugin finished");
	}
	gApi = 0;
}

EG_PLUGIN_EXPORT void eg_plugin_event(const EGPluginEvent *event) {
	if (!gApi || !event || event->type != EGPluginEventIncomingMessage) {
		return;
	}
	if (!StartsWith(event->text, "/echo ")) {
		return;
	}
	const char *reply = event->text + 6;
	if (!reply[0]) {
		return;
	}
	if (gApi->send_text_to(gApi->user, event->peer_id, reply)) {
		++gReplies;
		gApi->settings_set_int(gApi->user, "replies", gReplies);
	}
}
