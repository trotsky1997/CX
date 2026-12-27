# S40 G1 actual formatter direct utility dependency

CP64 actual matching front/back SDK original ordinary Native
cxfmt_cpp.cpp crossed source392 to source395:23-25 undeclared name,
the sole std::move(gap) call. Actual 2.334491893 s rc1, no object/link/
target. Raw /evidence/S40/receipts/cxfmt-cpp-original-selected-front-back.
The owning source currently includes algorithm/limits but not utility.
The actual selected SDK freestanding-headers/include/utility exports
the real cx::rt::move from cx/utility_core.hpp, not ambient host
or fake facade. Previously verified utility semantics remain untouched.

Add exactly one direct <utility> include to this actual owning TU.
All other source bytes, move operation and subsequent advance call
unchanged. Exact source boundary checks this one dependency addition.
One actual original ordinary Native compile matching CP64 only after
authorization. No repeated generic utility/Hosted fixture gates, no
new SDK or compatibility alias, no product/full Native or Strict claim.
The later advance call is outside this actual diagnosis. Measurements pending.


Actual source boundary PASS, source 20906 -> 20925 B, exactly one
direct include, sole move call and all other bytes unchanged; zero
compiler/link/target actions in boundary. Raw
/evidence/S40/receipts/cxfmt-utility-include-boundary/observation.json.
One actual original ordinary Native compile matching final CP64 crossed
prior std::move to cxfmt_cpp.cpp:397:9-15 no viable function for the
call advance(out.gaps[i]), 11.888061992 s rc1 (host slowdown, no
speed comparison). No original object/link/target/fallback/connect.
Raw /evidence/S40/receipts/cxfmt-cpp-original-direct-utility.
No previous Hosted/helper replay; partial original Native dependency
advance only.
