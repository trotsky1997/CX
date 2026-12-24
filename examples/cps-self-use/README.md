# CX's installed CPS component consumer

This source example uses the actual CX tool and eleven native package manifests, including Core, Model, Tensor, GPUI, Logging, Test, Async, TensorModel, GPUILogging and Core Regex. The two workspace mapping files select explicit
windows-x64-gnu or linux-x64 profiles. Public header files are fixed explicit
source declarations; the install path does not discover a directory of headers.
The mappings require completed dev and release build reports for the selected
profile. They do not supply or synthesize those reports.

Use the normal root workspace build entries for these packages and retain their
actual artifactReport objects or normal build-response objects. Put the actual
objects in a cx-build-artifact-reports/1 bundle with a reports array. Include
each product needed by both configurations. Missing products/configurations,
different package versions, target identities or conflicting destinations are
reported by the normal exporter.

From the CX repository root, with the matching actual report bundle:

    cx cps export-workspace --from . --installation examples/cps-self-use/workspace-windows-x64-gnu.json --artifacts YOUR_REPORT_BUNDLE.json --destination examples/cps-self-use/installed

The Linux mapping is workspace-linux-x64.json. The JSON response contains the
normal owning nativeLayout. Save that response as an explicit local JSON input
and deliver it through the ordinary installation command:

    cx cps install-package --installation YOUR_OBSERVED_EXPORT.json --artifacts YOUR_REPORT_BUNDLE.json --destination examples/cps-self-use/installed

Relative public source roots in export-workspace refer to the explicitly chosen
workspace. The owning observed export retains normalized source roots/files,
so saving it in another directory does not silently change its source checkout.
Standalone install-package mappings resolve relative source roots against the
explicit mapping file instead.

The Core/Model/Tensor/GPUI mappings expose the normal static products, public
include paths and actual public dependency declarations. Model also delivers
its existing cx/json.hpp compatibility header and the optional cx/core/model.hpp bridge.
A program using that bridge selects both Core and Model. Core's independent header facade includes its own cx/safety.hpp dependency. The cx executable is an opaque
tool component: its internal compiler includes, flags and private build
dependencies are not exported as client C++ usage. Its actual executable output
is still required by the report.

The consumer is an independent native project. From consumer/ after installation:

    cx run

It includes installed headers, computes a real owning F32 Tensor sigmoid, owns
the projected DataTable rows, draws through the normal GPUI View/Scene path and
serializes the observation and tensor metadata with cx-model's explicit descriptors, emits a GPUI log event, and transfers the owning serialized result using a bounded Core channel. Core is used by
the Tensor/result/UI types. No checkout include directory is configured.

The checked-in consumer selects Debug. Change the explicit configuration to
Release to consume that installed configuration. It uses cpp=29 and the same
CXC preview family as the original self packages. These mappings are not MSVC
C++29 profiles. Generic CXC BMIs are not published as interoperable IFCs;
the example exercises the installed header facade and actual libraries.
The separate MSVC CPP2 library example uses its explicit supported language and
Strict precondition path.

CX, system C/C++ runtimes and any platform drawing libraries retain their
ordinary runtime requirements. This mapping does not guess or copy ambient
system DLLs. It does not claim a full redistributable installer for every
optional Model/Tensor/GPUI integration.

The actual native Debug and Release product bundles remain the installation inputs.

### Focused installed-library consumer

The optional `cps_self_logging_installed_package` test driver takes the workspace root, the actual compiled Core archive, the actual compiled Logging archive, and an explicit installation prefix. It installs the two selected Debug components using the same CPS export and install interfaces, loads the installed descriptors, and returns the resolved include and library lists. The separate `logging-installed.cpp` program can be compiled using exactly those returned paths and consumes Core text normalization and the Logging ring sink. The driver labels its artifact inputs as a focused portable compilation observation. Pass `--regex <actual archive>` to additionally install the Core Regex component; the `regex-installed.cpp` example uses the returned usage lists.

The model-capnp-installed.cpp consumer exercises native model encoding and decoding against a CPS installation of cx-model and its declared cx-core dependency.

The tensor-model-installed.cpp and gpui-installed.cpp examples consume the native archives and public headers from the CPS prefix. The former runs F32 matmul and model metadata JSON round-trip; the latter exercises the document workspace and reactive tab model.
