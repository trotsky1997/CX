# GPUI native accessibility host

View::accessibility_snapshot exports the actual retained ElementTree after a
drawn frame settles. It does not invoke Model::render again. The snapshot owns
the existing Element accessibility data and is associated with that View and
drawn frame. ElementTree::root is a read-only borrowed accessor for lower-level
hosts, and build_element_accessibility also accepts the tree directly.

View::dispatch_accessibility preserves the normal UI owner thread and busy
guard while dispatching focus, activation and typed value actions. A pending
model/focus/layout change, another View's snapshot or an older frame returns
StaleSnapshot before using its routes. Rebuild after normal draw and explicit
notify rather than replaying old accessibility routes.

View::accessibility_callback supplies the existing native callback signature.
It owns its frame/factory and checks a weak View owner before using the View.
An expired View or a rejected/old-frame action returns false. This lets a native
provider retain its callback without retaining a live application View.

A typical host uses the same normal frame path:

    if (!view.needs_frame()) {
        auto snapshot = view.accessibility_snapshot(model_metadata);
        auto callback = view.accessibility_callback(snapshot, action_factory);
        window.set_accessibility(snapshot.tree(), std::move(callback));
    }

The Windows adapter refreshes its same HWND and root identity on repeated
set_accessibility calls. It owns the replacement data/callback, updates its
logical-to-native scale and notifies the existing MSAA root of changed
structure. Existing provider objects use the current snapshot, while removed
nodes remain absent. Root identity or owner-thread changes require the host's
explicit disconnect/reconnect. Window teardown disconnects the provider.

The actual cxdbg-gpui-workbench native entry installs this host callback after
stable Windows frames. Its material tables, menus, command query, loaded source,
Find, Go to Line, docking and notifications use the composed Workbench metadata
and action factories. Subsequent user actions redraw and replace that same
native AX root. X11 retains the existing unsupported set_accessibility result;
this stage does not add an AT-SPI service.

gpui-view-accessibility unit source exercises real View layout, owning values,
focus/click/typed actions, pending/old/other-view routes, weak callback lifetime
and portable native snapshot replacement. The CXDBG unit source sends a real
Find value change through the same callback used by its native host.
No compilation, native provider or test execution was performed.
