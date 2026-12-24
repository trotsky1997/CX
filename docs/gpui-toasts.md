# Toast notifications

ToastQueue owns messages, severity, stable monotonic IDs, dismissibility and
optional remaining durations under a caller-selected positive capacity. A full
queue rejects new items. Explicit dismissal and clear deliver owning removed
snapshots to the callback. Expiration removes all expired items before callbacks,
so newly enqueued callback messages do not inherit the elapsed budget.

ToastStackElement is a styled composable Element backed by a shared ToastQueue.
Rows have a real horizontal message/dismiss layout, and nondismissible messages
remain ordinary noninteractive scene content. Click and Enter/Space use the
same dismiss action path. ToastView retains its queue()/push/dismiss/tick API
and is a ready normal View model. shared_queue() exposes ownership for explicit
larger application composition.

ToastEnqueue, ToastDismiss, ToastElapsed and ToastClear are typed actions.
The existing toast.dismiss action name still works on a focused dismiss button.
User dismissals respect dismissible=false. Programmatic queue dismiss/clear
remain available for the application. Successful changes explicitly notify the
View. Dismiss-button focus moves to another dismiss control or the stack;
expiration does not request focus.

Elapsed durations are supplied by the owner. No timer, scheduler, native event
loop or thread is installed, and duration changes that remove nothing do not
request another frame. Applications can post their own explicit time events
through the existing Dispatcher.

accessibility(base) owns metadata for the stack, rows, messages and dismiss
buttons. Numeric IDs derive from monotonic toast IDs, so removal of another
item does not renumber a surviving item. Static notifications remain present
in the normal AX snapshot. The first stage does not add platform live-region
announcements, animations or clickable notification-body callbacks.

Registered source units cover owning queue lifetime/reentrant expiration,
capacity/durations, real row geometry, normal typed and keyboard dismissal,
complete AX snapshots/activation and the ready View. No builds or tests were
executed for this change.
