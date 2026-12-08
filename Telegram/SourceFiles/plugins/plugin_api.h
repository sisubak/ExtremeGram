/*
This file is part of ExtremeGram Desktop,
the unofficial app based on Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define EG_PLUGIN_API_VERSION 1u

#if defined(_WIN32)
#define EG_PLUGIN_EXPORT __declspec(dllexport)
#else
#define EG_PLUGIN_EXPORT __attribute__((visibility("default")))
#endif

typedef enum EGPluginLogLevel {
	EGPluginLogInfo = 0,
	EGPluginLogWarning = 1,
	EGPluginLogError = 2,
} EGPluginLogLevel;

typedef enum EGPluginEventType {
	EGPluginEventIncomingMessage = 1,
	EGPluginEventMessageSent = 2,
	EGPluginEventActiveChatChanged = 3,
} EGPluginEventType;

typedef struct EGPluginInfo {
	uint32_t api_version;
	const char *id;
	const char *name;
	const char *version;
	const char *author;
	const char *description;
} EGPluginInfo;

typedef struct EGPluginEvent {
	uint32_t type;
	int64_t peer_id;
	int64_t message_id;
	const char *text;
	const char *sender_name;
} EGPluginEvent;

typedef struct EGHostApi {
	uint32_t struct_size;
	void *user;
	void (*log)(void *user, int32_t level, const char *message);
	const char *(*plugin_id)(void *user);
	const char *(*plugin_directory)(void *user);
	int32_t (*settings_get_bool)(void *user, const char *key, int32_t fallback);
	void (*settings_set_bool)(void *user, const char *key, int32_t value);
	int32_t (*settings_get_int)(void *user, const char *key, int32_t fallback);
	void (*settings_set_int)(void *user, const char *key, int32_t value);
	int32_t (*settings_get_string)(
		void *user,
		const char *key,
		const char *fallback,
		char *buffer,
		int32_t buffer_size);
	void (*settings_set_string)(void *user, const char *key, const char *value);
	int32_t (*send_text)(void *user, const char *text);
	int32_t (*send_text_to)(void *user, int64_t peer_id, const char *text);
	int64_t (*active_chat_peer_id)(void *user);
	void (*show_toast)(void *user, const char *text);
	int32_t (*contains_telegram_link)(void *user, const char *text);
	int32_t (*strip_telegram_links)(
		void *user,
		const char *text,
		char *buffer,
		int32_t buffer_size);
} EGHostApi;

typedef const EGPluginInfo *(*EGPluginInfoFunction)(void);
typedef int32_t (*EGPluginInitFunction)(const EGHostApi *api);
typedef void (*EGPluginFinishFunction)(void);
typedef void (*EGPluginEventFunction)(const EGPluginEvent *event);

#ifdef __cplusplus
}
#endif
