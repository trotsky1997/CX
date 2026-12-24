# GPUI breadcrumb

The headless example owns a workspace/package/source/file path. Left moves
focus to Sources without changing the path, and Enter activates that ancestor.
The application callback receives an owning prefix and copies its explicit
navigation target. No filesystem operation or external navigation is automatic.

It uses the normal BreadcrumbView/ElementTree/Scene path. Source and CMake
entries were registered without build or test execution.
