#include "action_keymap.hpp"

// ActionKeymap is header-defined so callers can use its small dispatch API
// without requiring a separate runtime object. This translation unit provides
// the requested library source file and ensures the public header is compiled
// as part of normal library builds.
