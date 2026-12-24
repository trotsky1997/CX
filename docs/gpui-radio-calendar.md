# RadioGroup and Calendar

RadioGroupState owns up to 4096 items with unique nonzero IDs, labels, values
and enabled flags. Click/Enter/Space selects one enabled radio. Direction keys
wrap through enabled items; Home/End choose the first/last enabled item.
RadioGroupChoose and RadioGroupNavigate use normal typed action routing.
RadioGroupElement is styled and composable; RadioGroupView supplies the normal
Render(Context) notification/focus path. Existing raw render() and owned
accessibility-description vectors remain available.

RadioGroupElement::accessibility(base) and the ready View's overload expose
normal Group/RadioButton metadata with checked state. Windows uses its radio
button role and checked flag, and normal AX activation selects through the
same Element input path.

CalendarDate is a Gregorian civil date with years 1..9999. CalendarElement owns
shared state with a selected date, visible month, keyboard date and optional
minimum/maximum dates. Months have a real Monday-first six-week grid. Month
navigation leaves the selected date unchanged and moves keyboard focus into
the visible month; subsequent arrow navigation follows that visible date.
Left/Right move a day, Up/Down a week, and clicking a day selects it.
CalendarPreviousMonth, CalendarNextMonth and CalendarChoose are actual actions.
Unavailable days/month navigation are disabled and invalid action dates are
rejected. Month arithmetic uses a bounded wider intermediate.

CalendarElement::render(Context<Owner>&, key, callback) composes in an existing
View model; CalendarView is a ready Render model. Change callbacks receive real
selection changes, and month browsing explicitly notifies without reporting a
new selection. All generated containers, weekday labels, blank cells, navigation
and day controls have explicit IDs and owned AX metadata. Day buttons expose
their date text and selected state through normal accessibility activation.

The first stage has one selected date, a Monday-first English calendar and
ordinary focus traversal. It does not provide date ranges, time zones,
locale-derived week starts or remote event scheduling.
The source tests include real View keyboard/actions, normal AX selection,
disabled radio skipping, Gregorian/leap/year limits and visible-month behavior.
No compilation or test execution was performed.
