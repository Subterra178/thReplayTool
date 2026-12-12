#include "ui/nativeMenu.h"
#include <string>
#include <utility>
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#elif defined(TH_HAS_LINUX_DBUSMENU)
#include <gio/gio.h>
#include <libdbusmenu-glib/server.h>
#include <X11/Xlib.h>
#endif

struct NativeMenu::Impl {
    Handler handler;
    bool active = false;

#if defined(_WIN32)
    static constexpr wchar_t kWindowProperty[] = L"thReplayViewer.NativeMenu";
    static constexpr UINT kOpenId = 41001;
    static constexpr UINT kCloseId = 41002;
    static constexpr UINT kExportCsvId = 41003;
    static constexpr UINT kExportXlsxId = 41004;

    HWND hwnd = nullptr;
    HMENU menu = nullptr;
    WNDPROC previousProc = nullptr;

    static std::wstring toWide(const char* text) {
        const int length = MultiByteToWideChar(CP_UTF8, 0, text, -1, nullptr, 0);
        if (length <= 0) return {};
        std::wstring result(static_cast<size_t>(length), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, text, -1, result.data(), length);
        result.pop_back();
        return result;
    }

    static LRESULT CALLBACK windowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
        auto* self = static_cast<Impl*>(GetPropW(window, kWindowProperty));
        if (self && message == WM_COMMAND && lParam == 0) {
            Command command = Command::Open;
            bool handled = true;
            switch (LOWORD(wParam)) {
            case kOpenId: command = Command::Open;
                break;
            case kCloseId: command = Command::CloseTab;
                break;
            case kExportCsvId: command = Command::ExportCsv;
                break;
            case kExportXlsxId: command = Command::ExportXlsx;
                break;
            default: handled = false;
                break;
            }
            if (handled) {
                if (self->handler) self->handler(command);
                return 0;
            }
        }
        if (self && message == WM_NCDESTROY) {
            const WNDPROC previous = self->previousProc;
            RemovePropW(window, kWindowProperty);
            self->hwnd = nullptr;
            self->previousProc = nullptr;
            self->active = false;
            return previous
                       ? CallWindowProcW(previous, window, message, wParam, lParam)
                       : DefWindowProcW(window, message, wParam, lParam);
        }
        return self && self->previousProc
                   ? CallWindowProcW(self->previousProc, window, message, wParam, lParam)
                   : DefWindowProcW(window, message, wParam, lParam);
    }

    bool initialize(SDL_Window* window, bool japanese) {
        const SDL_PropertiesID properties = SDL_GetWindowProperties(window);
        hwnd = static_cast<HWND>(SDL_GetPointerProperty(properties, SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr));
        if (!hwnd) return false;

        menu = CreateMenu();
        HMENU fileMenu = CreatePopupMenu();
        if (!menu || !fileMenu) {
            if (fileMenu) DestroyMenu(fileMenu);
            if (menu) DestroyMenu(menu);
            menu = nullptr;
            return false;
        }

        const auto appendItem = [&](UINT id, const char* label) {
            const std::wstring wideLabel = toWide(label);
            return AppendMenuW(fileMenu, MF_STRING, id, wideLabel.c_str()) != FALSE;
        };
        const char* openLabel = japanese ? "開く...\tCtrl+O" : "Open...\tCtrl+O";
        const char* closeLabel = japanese ? "タブを閉じる\tCtrl+W" : "Close tab\tCtrl+W";
        const char* csvLabel = japanese ? "フレームデータをCSVに書き出す..." : "Export frames to CSV...";
        const char* xlsxLabel = japanese ? "フレームデータをExcel(xlsx)に書き出す..." : "Export frames to Excel (xlsx)...";
        bool itemsAdded = appendItem(kOpenId, openLabel) &&
            appendItem(kCloseId, closeLabel) &&
            AppendMenuW(fileMenu, MF_SEPARATOR, 0, nullptr) &&
            appendItem(kExportCsvId, csvLabel) &&
            appendItem(kExportXlsxId, xlsxLabel);
        const std::wstring fileLabel = toWide(japanese ? "ファイル" : "File");
        itemsAdded = itemsAdded && AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(fileMenu), fileLabel.c_str());
        if (!itemsAdded) {
            DestroyMenu(fileMenu);
            DestroyMenu(menu);
            menu = nullptr;
            return false;
        }

        if (!SetPropW(hwnd, kWindowProperty, this)) {
            DestroyMenu(menu);
            menu = nullptr;
            return false;
        }
        SetLastError(0);
        const LONG_PTR previous = SetWindowLongPtrW(hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&windowProc));
        if (previous == 0 && GetLastError() != 0) {
            RemovePropW(hwnd, kWindowProperty);
            DestroyMenu(menu);
            menu = nullptr;
            return false;
        }
        previousProc = reinterpret_cast<WNDPROC>(previous);
        if (!SetMenu(hwnd, menu)) {
            SetWindowLongPtrW(hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(previousProc));
            RemovePropW(hwnd, kWindowProperty);
            DestroyMenu(menu);
            menu = nullptr;
            previousProc = nullptr;
            return false;
        }
        DrawMenuBar(hwnd);
        active = true;
        update(false);
        return true;
    }

    void update(bool hasDocument) {
        if (!active || !menu) return;
        const UINT state = MF_BYCOMMAND | (hasDocument ? MF_ENABLED : MF_GRAYED);
        EnableMenuItem(menu, kCloseId, state);
        EnableMenuItem(menu, kExportCsvId, state);
        EnableMenuItem(menu, kExportXlsxId, state);
        DrawMenuBar(hwnd);
    }

    void processEvents() {
    }

    void shutdown() {
        if (hwnd && IsWindow(hwnd)) {
            if (menu) SetMenu(hwnd, nullptr);
            if (previousProc) SetWindowLongPtrW(hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(previousProc));
            RemovePropW(hwnd, kWindowProperty);
            DrawMenuBar(hwnd);
        }
        if (menu) DestroyMenu(menu);
        menu = nullptr;
        hwnd = nullptr;
        previousProc = nullptr;
        active = false;
    }
#elif defined(TH_HAS_LINUX_DBUSMENU)
    static constexpr const char* kRegistrar = "com.canonical.AppMenu.Registrar";
    static constexpr const char* kRegistrarPath = "/com/canonical/AppMenu/Registrar";
    static constexpr const char* kRegistrarInterface = "com.canonical.AppMenu.Registrar";
    static constexpr const char* kMenuPath = "/org/threplayviewer/MenuBar";

    GDBusConnection* connection = nullptr;
    DbusmenuServer* server = nullptr;
    DbusmenuMenuitem* root = nullptr;
    DbusmenuMenuitem* closeItem = nullptr;
    DbusmenuMenuitem* exportCsvItem = nullptr;
    DbusmenuMenuitem* exportXlsxItem = nullptr;
    Display* display = nullptr;
    Window xwindow = 0;
    bool registered = false;

    static void itemActivated(DbusmenuMenuitem* item, guint /*timestamp*/, gpointer data) {
        auto* self = static_cast<Impl*>(data);
        const int command = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(item), "thReplayViewer-command")) - 1;
        if (self->handler && command >= static_cast<int>(Command::Open) && command <= static_cast<int>(
            Command::ExportXlsx)) {
            self->handler(static_cast<Command>(command));
        }
    }

    static bool registrarAvailable(GDBusConnection* bus) {
        GError* error = nullptr;
        GVariant* result = g_dbus_connection_call_sync(
            bus, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus", "NameHasOwner",
            g_variant_new("(s)", kRegistrar), G_VARIANT_TYPE("(b)"), G_DBUS_CALL_FLAGS_NONE, 500, nullptr, &error);
        if (!result) {
            if (error) g_error_free(error);
            return false;
        }
        gboolean hasOwner = FALSE;
        g_variant_get(result, "(b)", &hasOwner);
        g_variant_unref(result);
        return hasOwner != FALSE;
    }

    DbusmenuMenuitem* appendItem(DbusmenuMenuitem* parent, const char* label, Command command, bool enabled) {
        DbusmenuMenuitem* item = dbusmenu_menuitem_new();
        if (!item) return nullptr;
        dbusmenu_menuitem_property_set(item, DBUSMENU_MENUITEM_PROP_LABEL, label);
        dbusmenu_menuitem_property_set_bool(item, DBUSMENU_MENUITEM_PROP_ENABLED, enabled);
        g_object_set_data(G_OBJECT(item), "thReplayViewer-command", GINT_TO_POINTER(static_cast<int>(command) + 1));
        g_signal_connect(item, DBUSMENU_MENUITEM_SIGNAL_ITEM_ACTIVATED, G_CALLBACK(itemActivated), this);
        if (!dbusmenu_menuitem_child_append(parent, item)) {
            g_object_unref(item);
            return nullptr;
        }
        g_object_unref(item);
        return item;
    }

    bool appendSeparator(DbusmenuMenuitem* parent) {
        DbusmenuMenuitem* item = dbusmenu_menuitem_new();
        if (!item) return false;
        dbusmenu_menuitem_property_set(item, DBUSMENU_MENUITEM_PROP_TYPE, "separator");
        const bool appended = dbusmenu_menuitem_child_append(parent, item) != FALSE;
        g_object_unref(item);
        return appended;
    }

    bool initialize(SDL_Window* window, bool japanese) {
        const SDL_PropertiesID properties = SDL_GetWindowProperties(window);
        display = static_cast<Display*>(
            SDL_GetPointerProperty(properties, SDL_PROP_WINDOW_X11_DISPLAY_POINTER, nullptr));
        xwindow = static_cast<Window>(SDL_GetNumberProperty(properties, SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0));
        if (!display || !xwindow) return false;

        GError* error = nullptr;
        connection = g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, &error);
        if (!connection) {
            if (error) g_error_free(error);
            return false;
        }
        if (!registrarAvailable(connection)) return false;

        server = dbusmenu_server_new(kMenuPath);
        root = dbusmenu_menuitem_new();
        DbusmenuMenuitem* fileItem = dbusmenu_menuitem_new();
        if (!server || !root || !fileItem) {
            if (fileItem) g_object_unref(fileItem);
            return false;
        }

        dbusmenu_menuitem_property_set(root, DBUSMENU_MENUITEM_PROP_CHILD_DISPLAY,
                                       DBUSMENU_MENUITEM_CHILD_DISPLAY_SUBMENU);
        dbusmenu_menuitem_property_set(fileItem, DBUSMENU_MENUITEM_PROP_LABEL, japanese ? "ファイル" : "File");
        dbusmenu_menuitem_property_set(fileItem, DBUSMENU_MENUITEM_PROP_CHILD_DISPLAY,
                                       DBUSMENU_MENUITEM_CHILD_DISPLAY_SUBMENU);
        if (!dbusmenu_menuitem_child_append(root, fileItem)) {
            g_object_unref(fileItem);
            return false;
        }

        DbusmenuMenuitem* openItem = appendItem(fileItem, japanese ? "開く..." : "Open...", Command::Open, true);
        closeItem = appendItem(fileItem, japanese ? "タブを閉じる" : "Close tab", Command::CloseTab, false);
        const bool separatorAdded = appendSeparator(fileItem);
        exportCsvItem = appendItem(fileItem, japanese ? "フレームデータをCSVに書き出す..." : "Export frames to CSV...",
                                   Command::ExportCsv, false);
        exportXlsxItem = appendItem(
            fileItem, japanese ? "フレームデータをExcel(xlsx)に書き出す..." : "Export frames to Excel (xlsx)...",
            Command::ExportXlsx, false);
        if (!openItem || !closeItem || !separatorAdded || !exportCsvItem || !exportXlsxItem) {
            g_object_unref(fileItem);
            return false;
        }
        g_object_unref(fileItem);

        dbusmenu_server_set_root(server, root);
        GVariant* reply = g_dbus_connection_call_sync(
            connection, kRegistrar, kRegistrarPath, kRegistrarInterface, "RegisterWindow",
            g_variant_new("(uo)", static_cast<guint>(xwindow), kMenuPath), G_VARIANT_TYPE("()"),
            G_DBUS_CALL_FLAGS_NONE, 1000, nullptr, &error);
        if (!reply) {
            if (error) g_error_free(error);
            return false;
        }
        g_variant_unref(reply);
        registered = true;
        active = true;
        return true;
    }

    void update(bool hasDocument) {
        if (!active) return;
        dbusmenu_menuitem_property_set_bool(closeItem, DBUSMENU_MENUITEM_PROP_ENABLED, hasDocument);
        dbusmenu_menuitem_property_set_bool(exportCsvItem, DBUSMENU_MENUITEM_PROP_ENABLED, hasDocument);
        dbusmenu_menuitem_property_set_bool(exportXlsxItem, DBUSMENU_MENUITEM_PROP_ENABLED, hasDocument);
    }

    void processEvents() {
        while (g_main_context_pending(nullptr)) g_main_context_iteration(nullptr, FALSE);
    }

    void shutdown() {
        if (registered && connection) {
            GError* error = nullptr;
            GVariant* reply = g_dbus_connection_call_sync(
                connection, kRegistrar, kRegistrarPath, kRegistrarInterface, "UnregisterWindow",
                g_variant_new("(u)", static_cast<guint>(xwindow)), G_VARIANT_TYPE("()"),
                G_DBUS_CALL_FLAGS_NONE, 500, nullptr, &error);
            if (reply) g_variant_unref(reply);
            if (error) g_error_free(error);
        }
        if (server) dbusmenu_server_set_root(server, nullptr);
        if (root) g_object_unref(root);
        if (server) g_object_unref(server);
        if (connection) g_object_unref(connection);
        root = nullptr;
        server = nullptr;
        connection = nullptr;
        closeItem = nullptr;
        exportCsvItem = nullptr;
        exportXlsxItem = nullptr;
        registered = false;
        active = false;
    }
#else
    bool initialize(SDL_Window*, bool) { return false; }
    void update(bool) {
    }
    void processEvents() {
    }
    void shutdown() { active = false; }
#endif

    Impl(SDL_Window* window, bool japanese, Handler callback) : handler(std::move(callback)) {
        initialize(window, japanese);
    }

    ~Impl() { shutdown(); }
};

NativeMenu::NativeMenu(SDL_Window* window, bool japanese, Handler handler)
    : impl_(std::make_unique<Impl>(window, japanese, std::move(handler))) {
}

NativeMenu::~NativeMenu() = default;

bool NativeMenu::isActive() const {
    return impl_ && impl_->active;
}

void NativeMenu::update(bool hasDocument) {
    if (impl_) impl_->update(hasDocument);
}

void NativeMenu::processEvents() {
    if (impl_) impl_->processEvents();
}

void NativeMenu::shutdown() {
    if (impl_) impl_->shutdown();
}
