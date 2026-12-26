# S40 CP28 actual JSON std::any capability boundary

CP27 original Native CX main first stops at nlohmann/json.hpp:19975:10
any, actual 2.470332409 s, outer 2.641385648 s, no object/link/target.
Physical selected SDK has no std::any; no substitute implementation is
needed for CX JSON. Actual entire vendor source has two operational
uses of JSON_HAS_STATIC_RTTI: inclusion of any and exclusion of
std::any from the generic implicit-conversion overload. It does not
use that switch for typeid or dynamic_cast. Own source audit finds
std::any only in independent GPUI actions.hpp (opaque user action
payload, its own explicit include and any_cast) and the standard
documentation catalog. Neither is a JSON conversion operation.

Separate JSON_HAS_STD_ANY (default follows existing vendor
JSON_HAS_STATIC_RTTI for standalone vendor source) from actual
language RTTI. The single canonical CX-owned JSON profile explicitly
sets the optional std::any conversion-exclusion dependency to absent.
No old CX profile, host fallback, any facade, GPUI change or RTTI
suppression. Preserve actual default vendor behavior for unrelated
independent vendor consumers and the existing macro cleanup.
The absence of std::any does NOT establish Native support for all
JSON conversions, GPUI, RTTI/dynamic_cast, or full JSON operation.

Targeted maintenance test actual canonical profile before any:
four real get conversions, four implicit conversions, exact
parse/dump round trip, compile-time refusal of JSON get/operator
std::any and construction from std::any. Independent actual std::any
owner uses its own real header, copies actual JSON, and performs
type checks; actual polymorphic dynamic_cast/typeid stay active.
On the actual GNU test, the optional any include guard must be
absent before the independent any control. Record actual compile
and link wall time, executable extent and target exit42/output.
Actual Native original main is the relevant physical dependency
probe, once on the matching compiler; no redundant old direct
gate or fake successful Native vendor-body proof. Evidence pending.

Actual CP28 first targeted maintenance profile PASS. Exact g++
C++23 -O0 with current support/vendor source includes compile/link
4.501388738 s rc0, executable 726920 B; target42 .015948106 s.
No stderr in compilation or target. Raw json-any-profile-maintenance
compile-link.json/target.json and physical executable.
Actual stdout: JSON_ANY_PROFILE_PASS get=4 implicit=4 roundtrip=1
any_owner=2 rtti=2 negative_traits=3 wire=46. The fixture actually
requires absence of the GNU any header guard before the independent
explicit any include. No profile PCH, prior profile test or full
maintenance producer was repeated. Native original main still
awaits matching CP28, not claimed as accepted body or generation.

Actual matching CP28 original CX main crossed the previous
<any> dependency and reached the next genuine semantic frontier
nlohmann/json.hpp:21887:25: syntax error, JSON_CATCH
(std::out_of_range&) unnamed reference exception declaration.
Actual Native compile 2.372642402 s, enclosing 2.481904186 s;
no object, link or target. Raw cx-entry-selected-g1-cp28-worker-value-identity.
This demonstrates removal of the original physical any dependency,
not successful Native JSON compilation or a self-bootstrap generation.
