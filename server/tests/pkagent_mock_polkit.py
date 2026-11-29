#!/usr/bin/env python3
# pkagent_mock_polkit.py: a stand-in for polkitd on a private bus, for tests/pkagent_flow_test.c. It owns
# org.freedesktop.PolicyKit1, records what agents register and unregister, and on the test's request calls the
# agent's BeginAuthentication as polkitd would (details polkit.subject-pid, the identity unix-user), from its own
# connection (the name's owner) or from a second one (a stranger on the bus). Nothing here touches the real polkit.
import sys
from gi.repository import Gio, GLib

XML = """
<node>
  <interface name="org.freedesktop.PolicyKit1.Authority">
    <method name="RegisterAuthenticationAgent">
      <arg type="(sa{sv})" direction="in"/><arg type="s" direction="in"/><arg type="s" direction="in"/>
    </method>
    <method name="UnregisterAuthenticationAgent">
      <arg type="(sa{sv})" direction="in"/><arg type="s" direction="in"/>
    </method>
  </interface>
  <interface name="org.lordos.Test.MockPolkit">
    <method name="Begin">
      <arg type="u" name="pid" direction="in"/><arg type="s" name="action" direction="in"/>
      <arg type="u" name="uid" direction="in"/><arg type="b" name="stranger" direction="in"/>
      <arg type="s" name="cookie" direction="in"/>
    </method>
    <method name="Result"><arg type="s" name="cookie" direction="in"/><arg type="s" direction="out"/></method>
    <method name="Agents"><arg type="s" direction="out"/></method>
    <method name="Log"><arg type="s" direction="out"/></method>
  </interface>
</node>
"""

agents = {}      # pid -> (sender, path)
log = []
results = {}

def on_call(conn, sender, path, iface, method, params, inv):
    if method == "RegisterAuthenticationAgent":
        (kind, d), locale, opath = params.unpack()
        pid = d.get("pid", 0)
        if kind != "unix-process" or "start-time" not in d or pid in agents:
            inv.return_dbus_error("org.freedesktop.PolicyKit1.Error.Failed", "bad subject")
            return
        agents[pid] = (sender, opath)
        log.append("reg %d" % pid)
        inv.return_value(None)
    elif method == "UnregisterAuthenticationAgent":
        (kind, d), opath = params.unpack()
        pid = d.get("pid", 0)
        agents.pop(pid, None)
        log.append("unreg %d" % pid)
        inv.return_value(None)
    elif method == "Begin":
        pid, action, uid, stranger, cookie = params.unpack()
        target = next(iter(agents.values()), None)
        if target is None:
            inv.return_dbus_error("org.freedesktop.PolicyKit1.Error.Failed", "no agent")
            return
        results[cookie] = "pending"
        args = GLib.Variant("(sssa{ss}sa(sa{sv}))", (action, "Authentication is needed to run `/usr/bin/id' as the super user",
                            "", {"polkit.subject-pid": str(pid), "polkit.caller-pid": str(pid)}, cookie,
                            [("unix-user", {"uid": GLib.Variant("u", uid)})]))
        c = stranger_conn if stranger else conn
        def done(src, res, cookie=cookie):
            try:
                src.call_finish(res)
                results[cookie] = "ok"
            except GLib.Error as e:
                results[cookie] = "error:" + (Gio.DBusError.get_remote_error(e) or str(e))
        c.call(target[0], target[1], "org.freedesktop.PolicyKit1.AuthenticationAgent", "BeginAuthentication",
               args, None, Gio.DBusCallFlags.NONE, 20000, None, done)
        inv.return_value(None)
    elif method == "Result":
        inv.return_value(GLib.Variant("(s)", (results.get(params.unpack()[0], "none"),)))
    elif method == "Agents":
        inv.return_value(GLib.Variant("(s)", (" ".join(str(p) for p in sorted(agents)),)))
    elif method == "Log":
        inv.return_value(GLib.Variant("(s)", (",".join(log),)))

addr = sys.argv[1]
def connect():
    return Gio.DBusConnection.new_for_address_sync(addr, Gio.DBusConnectionFlags.AUTHENTICATION_CLIENT |
                                                   Gio.DBusConnectionFlags.MESSAGE_BUS_CONNECTION, None, None)
conn = connect()
stranger_conn = connect()
node = Gio.DBusNodeInfo.new_for_xml(XML)
for i in node.interfaces:
    conn.register_object("/org/freedesktop/PolicyKit1/Authority", i, on_call, None, None)
conn.call_sync("org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus", "RequestName",
               GLib.Variant("(su)", ("org.freedesktop.PolicyKit1", 4)), None, Gio.DBusCallFlags.NONE, -1, None)
print("ready", flush=True)
GLib.MainLoop().run()
