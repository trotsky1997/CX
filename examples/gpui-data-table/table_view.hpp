#pragma once

#include "../../support/cx/gpui/data_table_element.hpp"

namespace gpui_data_table_demo {
using namespace cx::gpui;

inline std::shared_ptr<DataTableState> make_inventory() {
    std::vector<DataTableColumn> columns={
        {"Component",200,100,320},{"Status",140,80,220},{"Owner",160,80,240}
    };
    std::vector<DataTableRow> rows={
        {101,{"Compiler","Ready","Toolchain"}},
        {102,{"Formatter","In progress","Language"}},
        {103,{"GPUI","In progress","Desktop"}},
        {104,{"HTTP","Ready","Core"}},
        {105,{"Workspace","Ready","Build"}},
        {106,{"Debugger","In progress","Tools"}},
        {107,{"Documents","Ready","Desktop"}},
        {108,{"Packages","Ready","Build"}}
    };
    return std::make_shared<DataTableState>(std::move(columns),std::move(rows),28,240,1);
}

inline DataTableView make_view(std::shared_ptr<DataTableState> inventory) {
    DataTableStyle options;
    options.accessible_label="Project inventory";
    options.header_height=36;
    return DataTableView("inventory",std::move(inventory),std::move(options));
}
}
