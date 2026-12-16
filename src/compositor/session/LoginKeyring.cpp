#include "compositor/session/LoginKeyring.hpp"

#include "core/log/Log.hpp"

#include <gio/gio.h>

#include <string>

namespace LunaDash {
namespace {

constexpr const char *kService = "org.freedesktop.secrets";
constexpr const char *kServicePath = "/org/freedesktop/secrets";
constexpr const char *kServiceInterface = "org.freedesktop.Secret.Service";
constexpr const char *kCollectionInterface = "org.freedesktop.Secret.Collection";
constexpr const char *kPromptInterface = "org.freedesktop.Secret.Prompt";
// Activating gnome-keyring can take a while on a cold start.
constexpr int kTimeoutMs = 30000;

// One unlock request walking through its D-Bus calls; deleted at the end of
// the walk, whichever step ends it.
struct Request {
  GCancellable *cancellable;
  GDBusConnection *bus = nullptr;
  std::string collection;

  explicit Request(GCancellable *cancel)
      : cancellable(G_CANCELLABLE(g_object_ref(cancel))) {}
  ~Request() {
    if (bus)
      g_object_unref(bus);
    g_object_unref(cancellable);
  }
};

void call(Request *request, const char *path, const char *interface,
          const char *method, GVariant *arguments, const char *reply,
          GAsyncReadyCallback done) {
  g_dbus_connection_call(request->bus, kService, path, interface, method,
                         arguments, G_VARIANT_TYPE(reply),
                         G_DBUS_CALL_FLAGS_NONE, kTimeoutMs,
                         request->cancellable, done, request);
}

// The reply of a call, or nullptr when it failed (the request is then over).
GVariant *finish(GObject *source, GAsyncResult *result, Request *request,
                 const char *step) {
  GError *error = nullptr;
  GVariant *reply =
      g_dbus_connection_call_finish(G_DBUS_CONNECTION(source), result, &error);
  if (!reply) {
    if (!g_error_matches(error, G_IO_ERROR, G_IO_ERROR_CANCELLED))
      logInfo("Login keyring: %s: %s", step, error->message);
    g_error_free(error);
    delete request;
  }
  return reply;
}

void prompted(GObject *source, GAsyncResult *result, gpointer data) {
  auto *request = static_cast<Request *>(data);
  if (GVariant *reply = finish(source, result, request, "prompt")) {
    g_variant_unref(reply);
    logInfo("Login keyring: asking for its password.");
    delete request;
  }
}

void unlocked(GObject *source, GAsyncResult *result, gpointer data) {
  auto *request = static_cast<Request *>(data);
  GVariant *reply = finish(source, result, request, "unlock");
  if (!reply)
    return;
  GVariant *done = nullptr;
  const char *prompt = nullptr;
  g_variant_get(reply, "(@ao&o)", &done, &prompt);
  const std::string promptPath = prompt;
  g_variant_unref(done);
  g_variant_unref(reply);
  // "/" means it opened without asking.
  if (promptPath == "/") {
    delete request;
    return;
  }
  call(request, promptPath.c_str(), kPromptInterface, "Prompt",
       g_variant_new("(s)", ""), "()", prompted);
}

void lockedRead(GObject *source, GAsyncResult *result, gpointer data) {
  auto *request = static_cast<Request *>(data);
  GVariant *reply = finish(source, result, request, "state");
  if (!reply)
    return;
  GVariant *value = nullptr;
  g_variant_get(reply, "(v)", &value);
  const bool locked = g_variant_is_of_type(value, G_VARIANT_TYPE_BOOLEAN) &&
                      g_variant_get_boolean(value);
  g_variant_unref(value);
  g_variant_unref(reply);
  if (!locked) {
    delete request;
    return;
  }
  const char *paths[] = {request->collection.c_str()};
  call(request, kServicePath, kServiceInterface, "Unlock",
       g_variant_new("(@ao)", g_variant_new_objv(paths, 1)), "(aoo)", unlocked);
}

void aliasRead(GObject *source, GAsyncResult *result, gpointer data) {
  auto *request = static_cast<Request *>(data);
  GVariant *reply = finish(source, result, request, "default collection");
  if (!reply)
    return;
  const char *path = nullptr;
  g_variant_get(reply, "(&o)", &path);
  request->collection = path;
  g_variant_unref(reply);
  // "/": no keyring yet. Its first user creates one, choosing a password.
  if (request->collection == "/") {
    delete request;
    return;
  }
  call(request, request->collection.c_str(), "org.freedesktop.DBus.Properties",
       "Get", g_variant_new("(ss)", kCollectionInterface, "Locked"), "(v)",
       lockedRead);
}

void busReady(GObject *, GAsyncResult *result, gpointer data) {
  auto *request = static_cast<Request *>(data);
  GError *error = nullptr;
  request->bus = g_bus_get_finish(result, &error);
  if (!request->bus) {
    if (!g_error_matches(error, G_IO_ERROR, G_IO_ERROR_CANCELLED))
      logInfo("Login keyring: no session bus: %s", error->message);
    g_error_free(error);
    delete request;
    return;
  }
  call(request, kServicePath, kServiceInterface, "ReadAlias",
       g_variant_new("(s)", "default"), "(o)", aliasRead);
}

} // namespace

LoginKeyring::LoginKeyring() : cancellable_(g_cancellable_new()) {}

LoginKeyring::~LoginKeyring() {
  g_cancellable_cancel(cancellable_);
  g_object_unref(cancellable_);
}

void LoginKeyring::unlock() {
  g_bus_get(G_BUS_TYPE_SESSION, cancellable_, busReady,
            new Request(cancellable_));
}

} // namespace LunaDash
