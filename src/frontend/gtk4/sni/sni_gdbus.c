#include "sni_gdbus.h"

#include <gio/gio.h>

static const char k_sni_xml[] =
    "<node>"
    "  <interface name='org.kde.StatusNotifierItem'>"
    "    <method name='ContextMenu'>"
    "      <arg name='x' type='i' direction='in'/>"
    "      <arg name='y' type='i' direction='in'/>"
    "    </method>"
    "    <method name='Activate'>"
    "      <arg name='x' type='i' direction='in'/>"
    "      <arg name='y' type='i' direction='in'/>"
    "    </method>"
    "    <method name='SecondaryActivate'>"
    "      <arg name='x' type='i' direction='in'/>"
    "      <arg name='y' type='i' direction='in'/>"
    "    </method>"
    "    <method name='Scroll'>"
    "      <arg name='delta' type='i' direction='in'/>"
    "      <arg name='orientation' type='s' direction='in'/>"
    "    </method>"
    "    <signal name='NewTitle'/>"
    "    <signal name='NewIcon'/>"
    "    <signal name='NewAttentionIcon'/>"
    "    <signal name='NewOverlayIcon'/>"
    "    <signal name='NewToolTip'/>"
    "    <signal name='NewStatus'>"
    "      <arg name='status' type='s'/>"
    "    </signal>"
    "    <property name='Category' type='s' access='read'/>"
    "    <property name='Id' type='s' access='read'/>"
    "    <property name='Title' type='s' access='read'/>"
    "    <property name='Status' type='s' access='read'/>"
    "    <property name='WindowId' type='u' access='read'/>"
    "    <property name='IconName' type='s' access='read'/>"
    "    <property name='IconPixmap' type='a(iiay)' access='read'/>"
    "    <property name='AttentionIconName' type='s' access='read'/>"
    "    <property name='OverlayIconName' type='s' access='read'/>"
    "    <property name='ToolTip' type='(sa(iiay)ss)' access='read'/>"
    "    <property name='ItemIsMenu' type='b' access='read'/>"
    "    <property name='Menu' type='o' access='read'/>"
    "  </interface>"
    "</node>";

static const char k_menu_xml[] =
    "<node>"
    "  <interface name='com.canonical.dbusmenu'>"
    "    <method name='GetLayout'>"
    "      <arg name='parentId' type='i' direction='in'/>"
    "      <arg name='recursionDepth' type='i' direction='in'/>"
    "      <arg name='propertyNames' type='as' direction='in'/>"
    "      <arg name='revision' type='u' direction='out'/>"
    "      <arg name='layout' type='(ia{sv}av)' direction='out'/>"
    "    </method>"
    "    <method name='GetGroupProperties'>"
    "      <arg name='ids' type='ai' direction='in'/>"
    "      <arg name='propertyNames' type='as' direction='in'/>"
    "      <arg name='properties' type='a(ia{sv})' direction='out'/>"
    "    </method>"
    "    <method name='GetProperty'>"
    "      <arg name='id' type='i' direction='in'/>"
    "      <arg name='name' type='s' direction='in'/>"
    "      <arg name='value' type='v' direction='out'/>"
    "    </method>"
    "    <method name='Event'>"
    "      <arg name='id' type='i' direction='in'/>"
    "      <arg name='eventId' type='s' direction='in'/>"
    "      <arg name='data' type='v' direction='in'/>"
    "      <arg name='timestamp' type='u' direction='in'/>"
    "    </method>"
    "    <method name='EventGroup'>"
    "      <arg name='events' type='a(isvu)' direction='in'/>"
    "      <arg name='idErrors' type='ai' direction='out'/>"
    "    </method>"
    "    <method name='AboutToShow'>"
    "      <arg name='id' type='i' direction='in'/>"
    "      <arg name='needUpdate' type='b' direction='out'/>"
    "    </method>"
    "    <method name='AboutToShowGroup'>"
    "      <arg name='ids' type='ai' direction='in'/>"
    "      <arg name='updatesNeeded' type='ai' direction='out'/>"
    "      <arg name='idErrors' type='ai' direction='out'/>"
    "    </method>"
    "    <signal name='LayoutUpdated'>"
    "      <arg name='revision' type='u'/>"
    "      <arg name='parent' type='i'/>"
    "    </signal>"
    "    <signal name='ItemsPropertiesUpdated'>"
    "      <arg name='updatedProps' type='a(ia{sv})'/>"
    "      <arg name='removedProps' type='a(ias)'/>"
    "    </signal>"
    "    <property name='Version' type='u' access='read'/>"
    "    <property name='TextDirection' type='s' access='read'/>"
    "    <property name='Status' type='s' access='read'/>"
    "    <property name='IconThemePath' type='as' access='read'/>"
    "  </interface>"
    "</node>";

struct sniGDBUS {
  sniGDBUS_CALLBACKS callbacks;
  sniSTATE state;
  GDBusConnection *conn;
  GDBusNodeInfo *sni_info;
  GDBusNodeInfo *menu_info;
  guint sni_reg_id;
  guint menu_reg_id;
  guint watcher_id;
  guint menu_revision;
  bool registered;
};

static GVariant *build_item_props(const sniMENU_ITEM *item) {
  GVariantBuilder props;
  g_variant_builder_init(&props, G_VARIANT_TYPE("a{sv}"));
  if (!item) {
    g_variant_builder_add(&props, "{sv}", "children-display",
                          g_variant_new_string("submenu"));
    return g_variant_builder_end(&props);
  }
  if (item->is_separator) {
    g_variant_builder_add(&props, "{sv}", "type",
                          g_variant_new_string("separator"));
    g_variant_builder_add(&props, "{sv}", "visible",
                          g_variant_new_boolean(TRUE));
    return g_variant_builder_end(&props);
  }
  g_variant_builder_add(&props, "{sv}", "label",
                        g_variant_new_string(item->label ? item->label : ""));
  g_variant_builder_add(&props, "{sv}", "visible",
                        g_variant_new_boolean(TRUE));
  g_variant_builder_add(&props, "{sv}", "enabled",
                        g_variant_new_boolean(TRUE));
  if (item->icon_name && item->icon_name[0]) {
    g_variant_builder_add(&props, "{sv}", "icon-name",
                          g_variant_new_string(item->icon_name));
  }
  if (item->is_danger) {
    g_variant_builder_add(&props, "{sv}", "x3d-danger",
                          g_variant_new_boolean(TRUE));
  }
  return g_variant_builder_end(&props);
}

static GVariant *build_menu_layout(int parent_id, int depth) {
  if (parent_id != 0) {
    const sniMENU_ITEM *item = sni_menu_find((sniMENU_ID)parent_id);
    GVariantBuilder empty_children;
    g_variant_builder_init(&empty_children, G_VARIANT_TYPE("av"));
    return g_variant_new("(i@a{sv}@av)", parent_id, build_item_props(item),
                         g_variant_builder_end(&empty_children));
  }

  GVariantBuilder children;
  g_variant_builder_init(&children, G_VARIANT_TYPE("av"));
  if (depth != 0) {
    size_t count = 0;
    const sniMENU_ITEM *items = sni_menu_catalog(&count);
    for (size_t i = 0; i < count; i++) {
      GVariantBuilder leaf_children;
      g_variant_builder_init(&leaf_children, G_VARIANT_TYPE("av"));
      GVariant *node = g_variant_new("(i@a{sv}@av)", (gint32)items[i].id,
                                     build_item_props(&items[i]),
                                     g_variant_builder_end(&leaf_children));
      g_variant_builder_add(&children, "v", node);
    }
  }
  return g_variant_new("(i@a{sv}@av)", 0, build_item_props(NULL),
                       g_variant_builder_end(&children));
}

static void on_sni_method_call(GDBusConnection *conn, const gchar *sender,
                               const gchar *object_path,
                               const gchar *interface_name,
                               const gchar *method_name, GVariant *parameters,
                               GDBusMethodInvocation *invocation,
                               gpointer userdata) {
  (void)conn;
  (void)sender;
  (void)object_path;
  (void)interface_name;
  sniGDBUS *ctx = userdata;
  if (!ctx) {
    g_dbus_method_invocation_return_value(invocation, NULL);
    return;
  }
  if (strcmp(method_name, "Activate") == 0 ||
      strcmp(method_name, "SecondaryActivate") == 0) {
    gint32 x = 0, y = 0;
    g_variant_get(parameters, "(ii)", &x, &y);
    if (ctx->callbacks.on_activate)
      ctx->callbacks.on_activate((int)x, (int)y, ctx->callbacks.userdata);
    g_dbus_method_invocation_return_value(invocation, NULL);
    return;
  }
  if (strcmp(method_name, "ContextMenu") == 0 ||
      strcmp(method_name, "Scroll") == 0) {
    g_dbus_method_invocation_return_value(invocation, NULL);
    return;
  }
  g_dbus_method_invocation_return_error(invocation, G_DBUS_ERROR,
                                        G_DBUS_ERROR_UNKNOWN_METHOD,
                                        "Unknown method %s", method_name);
}

static GVariant *on_sni_get_property(GDBusConnection *conn, const gchar *sender,
                                     const gchar *object_path,
                                     const gchar *interface_name,
                                     const gchar *property_name, GError **error,
                                     gpointer userdata) {
  (void)conn;
  (void)sender;
  (void)object_path;
  (void)interface_name;
  (void)error;
  sniGDBUS *ctx = userdata;
  if (!ctx)
    return NULL;
  if (strcmp(property_name, "Category") == 0)
    return g_variant_new_string("Hardware");
  if (strcmp(property_name, "Id") == 0)
    return g_variant_new_string("x3d-toggle");
  if (strcmp(property_name, "Title") == 0)
    return g_variant_new_string(ctx->state.title[0] ? ctx->state.title
                                                    : "X3D Toggle");
  if (strcmp(property_name, "Status") == 0)
    return g_variant_new_string(ctx->state.status[0] ? ctx->state.status
                                                     : "Active");
  if (strcmp(property_name, "WindowId") == 0)
    return g_variant_new_uint32(0);
  if (strcmp(property_name, "IconName") == 0)
    return g_variant_new_string(ctx->state.icon_name[0]
                                    ? ctx->state.icon_name
                                    : "x3d-toggle-symbolic");
  if (strcmp(property_name, "IconPixmap") == 0) {
    GVariantBuilder pixmaps;
    g_variant_builder_init(&pixmaps, G_VARIANT_TYPE("a(iiay)"));
    return g_variant_builder_end(&pixmaps);
  }
  if (strcmp(property_name, "AttentionIconName") == 0)
    return g_variant_new_string(ctx->state.attention_icon);
  if (strcmp(property_name, "OverlayIconName") == 0)
    return g_variant_new_string("");
  if (strcmp(property_name, "ItemIsMenu") == 0)
    return g_variant_new_boolean(FALSE);
  if (strcmp(property_name, "Menu") == 0)
    return g_variant_new_object_path("/MenuBar");
  if (strcmp(property_name, "ToolTip") == 0) {
    GVariantBuilder pixmaps;
    g_variant_builder_init(&pixmaps, G_VARIANT_TYPE("a(iiay)"));
    return g_variant_new("(s@a(iiay)ss)",
                         ctx->state.icon_name[0] ? ctx->state.icon_name
                                                 : "x3d-toggle-symbolic",
                         g_variant_builder_end(&pixmaps),
                         ctx->state.title[0] ? ctx->state.title : "X3D Toggle",
                         ctx->state.tooltip_desc);
  }
  return NULL;
}

static void on_menu_method_call(GDBusConnection *conn, const gchar *sender,
                                const gchar *object_path,
                                const gchar *interface_name,
                                const gchar *method_name, GVariant *parameters,
                                GDBusMethodInvocation *invocation,
                                gpointer userdata) {
  (void)conn;
  (void)sender;
  (void)object_path;
  (void)interface_name;
  sniGDBUS *ctx = userdata;
  if (!ctx) {
    g_dbus_method_invocation_return_value(invocation, NULL);
    return;
  }

  if (strcmp(method_name, "GetLayout") == 0) {
    gint32 parent_id = 0;
    gint32 depth = -1;
    GVariant *prop_names = NULL;
    g_variant_get(parameters, "(ii@as)", &parent_id, &depth, &prop_names);
    if (prop_names)
      g_variant_unref(prop_names);
    GVariant *layout = build_menu_layout((int)parent_id, (int)depth);
    g_dbus_method_invocation_return_value(
        invocation, g_variant_new("(u@(ia{sv}av))", ctx->menu_revision, layout));
    return;
  }

  if (strcmp(method_name, "GetGroupProperties") == 0) {
    GVariantIter *id_iter = NULL;
    GVariant *prop_names = NULL;
    g_variant_get(parameters, "(ai@as)", &id_iter, &prop_names);
    if (prop_names)
      g_variant_unref(prop_names);
    GVariantBuilder out;
    g_variant_builder_init(&out, G_VARIANT_TYPE("a(ia{sv})"));
    gint32 id = 0;
    while (id_iter && g_variant_iter_loop(id_iter, "i", &id)) {
      const sniMENU_ITEM *item =
          id == 0 ? NULL : sni_menu_find((sniMENU_ID)id);
      if (id == 0 || item)
        g_variant_builder_add(&out, "(i@a{sv})", id, build_item_props(item));
    }
    if (id_iter)
      g_variant_iter_free(id_iter);
    g_dbus_method_invocation_return_value(
        invocation, g_variant_new("(@a(ia{sv}))", g_variant_builder_end(&out)));
    return;
  }

  if (strcmp(method_name, "GetProperty") == 0) {
    gint32 id = 0;
    const gchar *name = NULL;
    g_variant_get(parameters, "(i&s)", &id, &name);
    const sniMENU_ITEM *item = sni_menu_find((sniMENU_ID)id);
    GVariant *val = NULL;
    if (item && name) {
      if (strcmp(name, "label") == 0)
        val = g_variant_new_string(item->label ? item->label : "");
      else if (strcmp(name, "icon-name") == 0)
        val = g_variant_new_string(item->icon_name ? item->icon_name : "");
      else if (strcmp(name, "type") == 0)
        val = g_variant_new_string(item->is_separator ? "separator"
                                                      : "standard");
      else if (strcmp(name, "visible") == 0 || strcmp(name, "enabled") == 0)
        val = g_variant_new_boolean(TRUE);
    }
    if (!val)
      val = g_variant_new_string("");
    g_dbus_method_invocation_return_value(invocation, g_variant_new("(v)", val));
    return;
  }

  if (strcmp(method_name, "Event") == 0) {
    gint32 id = 0;
    const gchar *event_id = NULL;
    GVariant *data = NULL;
    guint32 ts = 0;
    g_variant_get(parameters, "(i&svu)", &id, &event_id, &data, &ts);
    if (data)
      g_variant_unref(data);
    if (event_id && strcmp(event_id, "clicked") == 0 &&
        ctx->callbacks.on_menu_item) {
      const sniMENU_ITEM *item = sni_menu_find((sniMENU_ID)id);
      if (item && !item->is_separator)
        ctx->callbacks.on_menu_item(item->id, ctx->callbacks.userdata);
    }
    g_dbus_method_invocation_return_value(invocation, NULL);
    return;
  }

  if (strcmp(method_name, "EventGroup") == 0) {
    GVariantIter *iter = NULL;
    g_variant_get(parameters, "(a(isvu))", &iter);
    gint32 id = 0;
    const gchar *event_id = NULL;
    GVariant *data = NULL;
    guint32 ts = 0;
    while (iter && g_variant_iter_loop(iter, "(i&svu)", &id, &event_id, &data,
                                       &ts)) {
      if (event_id && strcmp(event_id, "clicked") == 0 &&
          ctx->callbacks.on_menu_item) {
        const sniMENU_ITEM *item = sni_menu_find((sniMENU_ID)id);
        if (item && !item->is_separator)
          ctx->callbacks.on_menu_item(item->id, ctx->callbacks.userdata);
      }
    }
    if (iter)
      g_variant_iter_free(iter);
    GVariantBuilder errs;
    g_variant_builder_init(&errs, G_VARIANT_TYPE("ai"));
    g_dbus_method_invocation_return_value(
        invocation, g_variant_new("(@ai)", g_variant_builder_end(&errs)));
    return;
  }

  if (strcmp(method_name, "AboutToShow") == 0) {
    gint32 id = 0;
    g_variant_get(parameters, "(i)", &id);
    (void)id;
    g_dbus_method_invocation_return_value(invocation,
                                          g_variant_new("(b)", FALSE));
    return;
  }

  if (strcmp(method_name, "AboutToShowGroup") == 0) {
    GVariantBuilder updates, errs;
    g_variant_builder_init(&updates, G_VARIANT_TYPE("ai"));
    g_variant_builder_init(&errs, G_VARIANT_TYPE("ai"));
    g_dbus_method_invocation_return_value(
        invocation, g_variant_new("(@ai@ai)", g_variant_builder_end(&updates),
                                  g_variant_builder_end(&errs)));
    return;
  }

  g_dbus_method_invocation_return_error(invocation, G_DBUS_ERROR,
                                        G_DBUS_ERROR_UNKNOWN_METHOD,
                                        "Unknown dbusmenu method %s",
                                        method_name);
}

static GVariant *on_menu_get_property(GDBusConnection *conn,
                                      const gchar *sender,
                                      const gchar *object_path,
                                      const gchar *interface_name,
                                      const gchar *property_name,
                                      GError **error, gpointer userdata) {
  (void)conn;
  (void)sender;
  (void)object_path;
  (void)interface_name;
  (void)error;
  (void)userdata;
  if (strcmp(property_name, "Version") == 0)
    return g_variant_new_uint32(3);
  if (strcmp(property_name, "TextDirection") == 0)
    return g_variant_new_string("ltr");
  if (strcmp(property_name, "Status") == 0)
    return g_variant_new_string("normal");
  if (strcmp(property_name, "IconThemePath") == 0) {
    GVariantBuilder arr;
    g_variant_builder_init(&arr, G_VARIANT_TYPE("as"));
    return g_variant_builder_end(&arr);
  }
  return NULL;
}

static const GDBusInterfaceVTable k_sni_vtable = {
    .method_call = on_sni_method_call,
    .get_property = on_sni_get_property,
    .set_property = NULL,
};

static const GDBusInterfaceVTable k_menu_vtable = {
    .method_call = on_menu_method_call,
    .get_property = on_menu_get_property,
    .set_property = NULL,
};

static void register_with_watcher(sniGDBUS *ctx) {
  if (!ctx || !ctx->conn)
    return;
  g_dbus_connection_call(ctx->conn, "org.kde.StatusNotifierWatcher",
                         "/StatusNotifierWatcher",
                         "org.kde.StatusNotifierWatcher",
                         "RegisterStatusNotifierItem",
                         g_variant_new("(s)", "/StatusNotifierItem"), NULL,
                         G_DBUS_CALL_FLAGS_NONE, 2000, NULL, NULL, NULL);
}

static void on_watcher_appeared(GDBusConnection *conn, const gchar *name,
                                const gchar *name_owner, gpointer userdata) {
  (void)conn;
  (void)name;
  (void)name_owner;
  register_with_watcher((sniGDBUS *)userdata);
}

sniGDBUS *sni_gdbus_new(const sniGDBUS_CALLBACKS *callbacks) {
  sniGDBUS *ctx = calloc(1, sizeof(*ctx));
  if (!ctx)
    return NULL;
  if (callbacks)
    ctx->callbacks = *callbacks;
  sni_state_init(&ctx->state);
  ctx->menu_revision = 1;
  ctx->sni_info = g_dbus_node_info_new_for_xml(k_sni_xml, NULL);
  ctx->menu_info = g_dbus_node_info_new_for_xml(k_menu_xml, NULL);
  return ctx;
}

bool sni_gdbus_start_on_connection(sniGDBUS *ctx, void *gdbus_conn) {
  if (!ctx || !gdbus_conn || !ctx->sni_info || !ctx->menu_info)
    return false;
  if (ctx->registered)
    return true;
  GDBusConnection *conn = G_DBUS_CONNECTION(gdbus_conn);
  ctx->conn = g_object_ref(conn);

  GError *err = NULL;
  ctx->sni_reg_id = g_dbus_connection_register_object(
      ctx->conn, "/StatusNotifierItem", ctx->sni_info->interfaces[0],
      &k_sni_vtable, ctx, NULL, &err);
  if (err || ctx->sni_reg_id == 0) {
    g_clear_error(&err);
    sni_gdbus_stop(ctx);
    return false;
  }

  ctx->menu_reg_id = g_dbus_connection_register_object(
      ctx->conn, "/MenuBar", ctx->menu_info->interfaces[0], &k_menu_vtable, ctx,
      NULL, &err);
  if (err || ctx->menu_reg_id == 0) {
    g_clear_error(&err);
    sni_gdbus_stop(ctx);
    return false;
  }

  ctx->watcher_id = g_bus_watch_name_on_connection(
      ctx->conn, "org.kde.StatusNotifierWatcher", G_BUS_NAME_WATCHER_FLAGS_NONE,
      on_watcher_appeared, NULL, ctx, NULL);
  register_with_watcher(ctx);
  ctx->registered = true;
  return true;
}

bool sni_gdbus_start(sniGDBUS *ctx) {
  if (!ctx)
    return false;
  if (ctx->registered)
    return true;
  GError *err = NULL;
  GDBusConnection *conn = g_bus_get_sync(G_BUS_TYPE_SESSION, NULL, &err);
  if (!conn) {
    g_clear_error(&err);
    return false;
  }
  bool ok = sni_gdbus_start_on_connection(ctx, conn);
  g_object_unref(conn);
  return ok;
}

void sni_gdbus_update(sniGDBUS *ctx, const sniSTATE *state) {
  if (!ctx || !state)
    return;
  ctx->state = *state;
  if (!ctx->registered || !ctx->conn)
    return;
  if (state->changed_title) {
    (void)g_dbus_connection_emit_signal(
        ctx->conn, NULL, "/StatusNotifierItem", "org.kde.StatusNotifierItem",
        "NewTitle", NULL, NULL);
  }
  if (state->changed_icon) {
    (void)g_dbus_connection_emit_signal(
        ctx->conn, NULL, "/StatusNotifierItem", "org.kde.StatusNotifierItem",
        "NewIcon", NULL, NULL);
    (void)g_dbus_connection_emit_signal(
        ctx->conn, NULL, "/StatusNotifierItem", "org.kde.StatusNotifierItem",
        "NewAttentionIcon", NULL, NULL);
  }
  if (state->changed_status) {
    (void)g_dbus_connection_emit_signal(
        ctx->conn, NULL, "/StatusNotifierItem", "org.kde.StatusNotifierItem",
        "NewStatus", g_variant_new("(s)", state->status), NULL);
  }
  if (state->changed_tooltip) {
    (void)g_dbus_connection_emit_signal(
        ctx->conn, NULL, "/StatusNotifierItem", "org.kde.StatusNotifierItem",
        "NewToolTip", NULL, NULL);
  }
}

bool sni_gdbus_is_registered(const sniGDBUS *ctx) {
  return ctx && ctx->registered;
}

const char *sni_gdbus_unique_name(const sniGDBUS *ctx) {
  if (!ctx || !ctx->conn)
    return NULL;
  return g_dbus_connection_get_unique_name(ctx->conn);
}

void sni_gdbus_stop(sniGDBUS *ctx) {
  if (!ctx)
    return;
  if (ctx->watcher_id != 0) {
    g_bus_unwatch_name(ctx->watcher_id);
    ctx->watcher_id = 0;
  }
  if (ctx->conn) {
    if (ctx->sni_reg_id != 0) {
      g_dbus_connection_unregister_object(ctx->conn, ctx->sni_reg_id);
      ctx->sni_reg_id = 0;
    }
    if (ctx->menu_reg_id != 0) {
      g_dbus_connection_unregister_object(ctx->conn, ctx->menu_reg_id);
      ctx->menu_reg_id = 0;
    }
    g_object_unref(ctx->conn);
    ctx->conn = NULL;
  }
  ctx->registered = false;
}

void sni_gdbus_free(sniGDBUS *ctx) {
  if (!ctx)
    return;
  sni_gdbus_stop(ctx);
  if (ctx->sni_info) {
    g_dbus_node_info_unref(ctx->sni_info);
    ctx->sni_info = NULL;
  }
  if (ctx->menu_info) {
    g_dbus_node_info_unref(ctx->menu_info);
    ctx->menu_info = NULL;
  }
  free(ctx);
}
