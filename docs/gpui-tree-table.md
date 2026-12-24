# Declarative TreeTable

TreeTableState owns a single-root TreeModel, multicolumn TreeTableRow records
and the normal DataTableState visible-row projection. TreeTableElement renders
that projection through DataTableElement, with a disclosure control and depth
indentation in the first column. TreeTableView is a ready Render model for
View<TreeTableView>.

Rows own stable nonzero IDs, parent IDs, cell strings and expansion flags.
Parent records may appear after their children. Sibling order follows the
supplied records. Empty trees are supported; nonempty trees require one root.
The first cell is the tree label, and rows are normalized to the column count.
The first stage allows 4096 nodes and 256 nesting levels. Duplicate IDs,
multiple roots, missing parents, cycles and excessive nesting return an error
before replacing live rows. The constructor reports those errors as
invalid_argument; set_rows reports an owning error string.

Clicking a row selects it. The first-column disclosure selects and expands or
collapses that branch; collapsing a selected descendant moves selection to its
ancestor through TreeModel's existing behavior. Left/Right use the model's
parent/first-child and collapse/expand navigation; Up/Down/Home/End, wheel
scrolling, column sizing and virtual visible rows use the existing DataTable
path. TreeTableSelect and TreeTableSetExpanded are typed normal actions.
Hidden nodes cannot be directly selected. The ready View explicitly notifies
and requests focus after selection/expansion; programmatic updates use the
normal Context::notify contract.

The table deliberately keeps hierarchical insertion order. Its headers do not
apply DataTable's flat sort. The new per-frame DataTable cell-content hook and
sort_columns flag preserve ordinary DataTable's existing defaults.

The AX metadata uses the normal Table/Row/Cell roles, including cell values,
selected rows, owned level/expanded labels and real Expand/Collapse buttons.
These controls route through the ordinary Element keyboard activation path.
The first stage does not implement editable cells, multiselection, sibling
sorting, remote lazy loading or an additional platform tree-grid backend.

The gpui-tree-table example presents nested debug variables and an owner-thread
Dispatcher update. Unit source covers actual Scene/input/AX actions, owned
row replacement and malformed hierarchy, selection when collapsing a branch,
and existing virtual row scrolling. No compilation or test execution was
performed in this development pass.
