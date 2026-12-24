# SPDX-License-Identifier: Apache-2.0
@0xd9f4a6c2b8017e53;

# Explicit schema for the existing cx-build-artifacts/1 JSON report.
# Public CX JSON reporting continues to use the JSON protocol.
struct BuildArtifactReport {
  format @0 :Text = "cx-build-artifacts/1";
  command @1 :Text = "build";
  status @2 :Text = "produced";
  ok @3 :Bool = true;
  workspace @4 :Text;
  target @5 :Text;
  targetTriple @6 :Text;
  configuration @7 :Text;
  artifacts @8 :List(BuildArtifact);
}

struct BuildArtifact {
  node @0 :Text;
  component @1 :Text;
  package @2 :Text;
  version @3 :Text;
  cpp @4 :UInt32;
  kind @5 :Text;
  path @6 :Text;
  configuration @7 :Text;
  role @8 :Text;
  target @9 :Text;
  targetTriple @10 :Text;
  sourceKind @11 :Text;
  sourceDirectory @12 :Text;
  workspaceMember @13 :Text;
  # hasLinkStatus/pointer presence distinguishes an omitted field from present Text.
  linkStatus @14 :Text;
}
