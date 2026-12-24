export module demo.core;
import demo.middle;
export inline constexpr int demo_value() { return middle_value() + 1; }
