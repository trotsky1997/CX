#include "../support/cx/gpui/drag_drop.hpp"

#include <cassert>
#include <string>
#include <vector>

using namespace cx::gpui;

int main() {
    DragDropState drag(5.0F);
    drag.set_targets({{1, {10, 10, 40, 40}, {DragPayloadType::text}},
                      {2, {60, 10, 40, 40}, {DragPayloadType::app_item}}});

    drag.pointer_down({0, 0}, TextDragPayload{"hello"});
    assert(drag.pointer_move({3, 0}).empty());
    assert(!drag.dragging());

    auto events = drag.pointer_move({10, 10});
    assert(drag.dragging());
    assert(events.size() == 2);
    assert(events[0].kind == DragDropEvent::Kind::enter && events[0].target == 1);
    assert(events[1].kind == DragDropEvent::Kind::hover && events[1].target == 1);

    events = drag.pointer_move({65, 20});
    assert(events.size() == 2);
    assert(events[0].kind == DragDropEvent::Kind::leave && events[0].target == 1);
    assert(events[1].kind == DragDropEvent::Kind::hover && events[1].target == 0);

    events = drag.pointer_up({20, 20});
    assert(events.size() == 3);
    assert(events[0].kind == DragDropEvent::Kind::enter && events[0].target == 1);
    assert(events[1].kind == DragDropEvent::Kind::drop && events[1].target == 1);
    assert(!drag.dragging());

    drag.pointer_down({0, 0}, AppItemDragPayload{42});
    (void)drag.pointer_move({60, 20});
    events = drag.cancel();
    assert(events.size() == 2);
    assert(events[0].kind == DragDropEvent::Kind::enter && events[0].target == 2);
    assert(events[1].kind == DragDropEvent::Kind::cancel);
    assert(!drag.dragging());
    return 0;
}
