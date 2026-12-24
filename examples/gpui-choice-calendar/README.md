# Radio group and calendar

The headless example selects a build configuration with RadioGroupView's real
Right-key path, then moves a CalendarView date by one week using Down.
Both controls use normal View/ElementTree/Scene input and explicit notification.
RadioGroupElement is composable in another render model; CalendarElement can
render with its owner's Context.

The source and CMake target are registered without build or test execution.
