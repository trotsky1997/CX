# Declarative GPUI tabs

The reusable tabs_view.hpp builds a notebook from owned content models and
the existing Tabs selection/MRU model. The main source sends that real
TabView through View, ElementTree layout and Scene draw, then uses the
existing UI-owner Dispatcher to update a content model, select its page
and request a new frame. It does not create an operating-system window.

A normal GPUI window host can keep the same View, forward InputEvent
values to dispatch(), call draw() for its viewport, and use
on_invalidate() to request its next frame. All tab controls and the active
content are ordinary declarative elements.

The tab bar accepts click, Enter/Space activation, Left/Right, Home/End,
and Ctrl+Tab / Ctrl+Shift+Tab. SelectTab, NextTab and PreviousTab are
typed local actions for menus or additional KeyBinding values.

Programmatic changes use View::update or Context::post and explicitly
notify after changing rendered state. Call request_focus with
tab_view_tab_id(view.key(), selected_id) when a programmatic change should
move focus into the selected header. Each content model remains owned by
its tab until close().

This example and its unit source were written without building or running
the application.
