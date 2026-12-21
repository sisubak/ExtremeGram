#pragma once

#include "custom/redesign.h"
#include "ui/ui_utility.h"
#include <cstring>
#include <QtCore/QLibrary>
#include <QtCore/QPointer>
#include <QtGui/QWindow>
#include <QtWidgets/QApplication>
#include <QtWidgets/QWidget>
#include <qpa/qplatformwindow_p.h>
#include <wayland-client.h>

namespace Platform {

class by_utf8xbot_83618 final : public QObject {
public:
	explicit by_utf8xbot_83618(QWidget *window)
	: QObject(window)
	, _window(window) {
		const auto app = qApp->nativeInterface<QNativeInterface::QWaylandApplication>();
		if (!app || !app->display() || !_marshal || !_listen || !_destroy || !_registryType) {
			return;
		}
		_compositor = reinterpret_cast<wl_proxy*>(app->compositor());
		_registry = _marshal(reinterpret_cast<wl_proxy*>(app->display()),
			WL_DISPLAY_GET_REGISTRY, _registryType, 1, 0, nullptr);
		if (!_registry) {
			return;
		}
		static auto listener = wl_registry_listener{
			[](void *data, wl_registry *, uint32_t name, const char *type, uint32_t) {
				auto &self = *static_cast<by_utf8xbot_83618*>(data);
				const auto kde = !std::strcmp(type, kKdeManager.name);
				if (self._manager || (!kde && std::strcmp(type, kManager.name))) {
					return;
				}
				const auto &interface = kde ? kKdeManager : kManager;
				self._manager = self._marshal(self._registry, WL_REGISTRY_BIND,
					&interface, 1, 0, name, type, 1U, nullptr);
				if (!self._manager) {
					return;
				}
				self._name = name;
				self._kde = kde;
				self._available = kde;
				if (!kde) {
					static auto capabilities = +[](void *context, wl_proxy*, uint32_t flags) {
						auto &state = *static_cast<by_utf8xbot_83618*>(context);
						state._available = (flags & 1);
						state.by_utf8xbot_83619();
					};
					self._listen(self._manager,
						reinterpret_cast<void(**)()>(&capabilities), &self);
				}
				self.by_utf8xbot_83619();
			},
			[](void *data, wl_registry *, uint32_t name) {
				auto &self = *static_cast<by_utf8xbot_83618*>(data);
				if (name == self._name) {
					self._available = false;
					self.by_utf8xbot_83619();
					self.by_utf8xbot_83620();
				}
			},
		};
		_listen(_registry, reinterpret_cast<void(**)()>(&listener), this);
	}

	~by_utf8xbot_83618() {
		by_utf8xbot_83621();
		by_utf8xbot_83620();
		if (_registry) {
			_destroy(_registry);
		}
	}

	void by_utf8xbot_83619() {
		const auto handle = _window->windowHandle();
		const auto native = handle
			? handle->nativeInterface<QNativeInterface::Private::QWaylandWindow>()
			: nullptr;
		if (native && native != _native) {
			if (_native) {
				disconnect(_native, nullptr, this, nullptr);
			}
			_native = native;
			using Native = QNativeInterface::Private::QWaylandWindow;
			connect(native, &Native::surfaceCreated, this, [this] {
				by_utf8xbot_83619();
			});
			connect(native, &Native::surfaceDestroyed, this, [this] {
				by_utf8xbot_83621();
				_window->setProperty(Custom::kBackdropAtom, 0U);
			});
		}
		const auto surface = (native && _window->isVisible() && _available
				&& handle->format().hasAlpha()
				&& Custom::DesignTokensForCurrentMode().cardProfile)
			? native->surface()
			: nullptr;
		if (surface == _surface) {
			return;
		}
		if (_kde && _effect && native && _surface == native->surface()) {
			_marshal(_manager, 1, nullptr, 1, 0, _surface);
		}
		by_utf8xbot_83621();
		if (surface && _kde) {
			_effect = _marshal(_manager, 0, &kKdeBlur, 1, 0, nullptr, surface);
			if (_effect) {
				_marshal(_effect, 1, nullptr, 1, 0, nullptr);
				_marshal(_effect, 0, nullptr, 1, 0);
			}
		} else if (surface && _regionType && _compositor) {
			if (const auto region = _marshal(_compositor,
					WL_COMPOSITOR_CREATE_REGION, _regionType, 1, 0, nullptr)) {
				_marshal(region, WL_REGION_ADD, nullptr, 1, 0, 0, 0, 65536, 65536);
				_effect = _marshal(_manager, 1, &kEffect, 1, 0, nullptr, surface);
				if (_effect) {
					_marshal(_effect, 1, nullptr, 1, 0, region);
				}
				_marshal(region, WL_REGION_DESTROY, nullptr, 1, kDestroy);
			}
		}
		_surface = _effect ? surface : nullptr;
		_window->setProperty(Custom::kBackdropAtom, _effect ? 1U : 0U);
		_window->update();
		Ui::ForceFullRepaint(_window);
	}

private:
	void by_utf8xbot_83620() {
		if (_manager) {
			if (_kde) {
				_destroy(_manager);
			} else {
				_marshal(_manager, 0, nullptr, 1, kDestroy);
			}
			_manager = nullptr;
			_name = 0;
		}
	}

	void by_utf8xbot_83621() {
		if (_effect) {
			_marshal(_effect, _kde ? 2 : 0, nullptr, 1, kDestroy);
			_effect = nullptr;
			_surface = nullptr;
		}
	}

	inline static const wl_message kManagerRequests[] = {
		{ "destroy", "", nullptr }, { "get_background_effect", "no", nullptr },
	};
	inline static const wl_message kCapabilities[] = { { "capabilities", "u", nullptr } };
	inline static const wl_message kEffectRequests[] = {
		{ "destroy", "", nullptr }, { "set_blur_region", "?o", nullptr },
	};
	inline static const wl_message kKdeRequests[] = {
		{ "create", "no", nullptr }, { "unset", "o", nullptr },
	};
	inline static const wl_message kBlurRequests[] = {
		{ "commit", "", nullptr }, { "set_region", "?o", nullptr }, { "release", "", nullptr },
	};
	inline static const wl_interface kManager = {
		"ext_background_effect_manager_v1", 1, 2, kManagerRequests, 1, kCapabilities,
	};
	inline static const wl_interface kEffect = {
		"ext_background_effect_surface_v1", 1, 2, kEffectRequests, 0, nullptr,
	};
	inline static const wl_interface kKdeManager = {
		"org_kde_kwin_blur_manager", 1, 2, kKdeRequests, 0, nullptr,
	};
	inline static const wl_interface kKdeBlur = {
		"org_kde_kwin_blur", 1, 3, kBlurRequests, 0, nullptr,
	};

	using Marshal = wl_proxy *(*)(wl_proxy*, uint32_t, const wl_interface*, uint32_t, uint32_t, ...);
	QWidget *const _window;
	QPointer<QNativeInterface::Private::QWaylandWindow> _native;
	QLibrary _lib{ QStringLiteral("libwayland-client.so.0") };
	const Marshal _marshal = reinterpret_cast<Marshal>(_lib.resolve("wl_proxy_marshal_flags"));
	static constexpr auto kDestroy = uint32_t(1);
	const decltype(&wl_proxy_add_listener) _listen
		= reinterpret_cast<decltype(&wl_proxy_add_listener)>(_lib.resolve("wl_proxy_add_listener"));
	const decltype(&wl_proxy_destroy) _destroy
		= reinterpret_cast<decltype(&wl_proxy_destroy)>(_lib.resolve("wl_proxy_destroy"));
	const wl_interface *_registryType = reinterpret_cast<const wl_interface*>(_lib.resolve("wl_registry_interface"));
	const wl_interface *_regionType = reinterpret_cast<const wl_interface*>(_lib.resolve("wl_region_interface"));
	wl_proxy *_compositor = nullptr;
	wl_proxy *_registry = nullptr;
	wl_proxy *_manager = nullptr;
	wl_proxy *_effect = nullptr;
	wl_surface *_surface = nullptr;
	uint32_t _name = 0;
	bool _kde = false;
	bool _available = false;
};

}
