# S40 G1 · Native project configuration

This checkpoint exercises the production project config command through
its package and config fields, command parser, manifest and program
validators, policy evaluator, explanation renderer and checksum producer.
The small driver takes the project directory first. The main CLI and the
driver share the same option declarations. Global routing, SDK selection
and process dispatch still require the complete product.

## Reproduce

Use an installed ordinary Native Linux SDK that provides
cx/content_sha256.hpp, Python 3.11+, GNU C++23 and OpenSSL development
headers. For a cross-host run provide --runner to both scripts and use
the same absolute project and build paths on both sides.

~~~sh
out=$(mktemp -d)
python3 tests/s40_native_manifest_loader.py --config --sdk "$SDK" --output "$out/native"
"$out/native/config_command_cli" . --check --json
"$out/native/config_command_cli" . --explain cpp --json
python3 tests/cx_s40_config_command_compare.py --build "$out/native" --output "$out/current"
mkdir "$out/before"
git archive 8c55ce66e4f69318db5f772c6ebb94e694f3ab3b src support third_party/include |
  tar -xf - -C "$out/before"
python3 tests/cx_s40_config_command_compare.py --build "$out/native" \
  --source "$out/before" --output "$out/prior"
~~~

The comparison accepts --reference for a prebuilt hosted executable and
--project for an independent CX source tree. Each comparison saves both
output streams. It checks the exact exit status and bytes, except for
config-check JSON where it compares the entire parsed value after
validating and removing the measured elapsedNs. Python independently
recomputes SHA-256 of the compact, sorted, UTF-8 resolved configuration.

## Results

The first installed build used CXC driver
c2aca2dea012ad91fdbb39d841359753975807628b64b9730d110496031b293c.
It compiled 47 production units and six test drivers, plus a second
manifest build with the embedded schema. The config driver linked 48
inputs into 2,188,056 bytes. The dependency facts identify the installed
SHA-256 header. Hosted builds still use OpenSSL or BCrypt for memory and
file digests. The hosted codec harness passed 66 digest vectors,
canonical Base64 and bounded input checks.

In each of two runs against the prior and revised GNU implementations,
13 requests succeeded, ten returned 1, and the incompatible --toml
and --json pair returned 108. The checks cover the 634-source root
configuration, value origins, feature and experiment overrides,
authored TOML, workspace and member selection, program names at 80 and
81 bytes, invalid names, linked entries and located errors.
The actual 225-member workspace reaches the S22 limit of 128 physical
manifest observations on a single --workspace --check request. That
refusal is required. A two-member workspace passes the same command.
The separate project package comparison covers individual member requests.
