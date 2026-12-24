# GPUI notifications

This headless example pushes a saved-workspace toast and a persistent debugger
status through real typed actions. An explicit owner-thread elapsed budget
expires the temporary notification through Dispatcher; no timer or background
thread is created.

ToastStackElement can share an owned ToastQueue with a larger application or
DockPanel and forward on_changed to that owner's Context. ToastView is the
ready normal View model.

Source and CMake entries are registered without compilation or execution.
