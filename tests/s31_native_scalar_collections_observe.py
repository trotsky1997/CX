# SPDX-License-Identifier: Apache-2.0
"""Validate actual selected array proof for the concrete production storage."""
ARRAY_SCOPE = "native-core-fixed-array-v1"
ARRAY_COUNTERS = (
    "arrayAliasChecks", "arrayLayoutChecks", "arrayLifetimeChecks",
    "arrayBoundsChecks", "arrayReadChecks", "arrayWriteChecks",
    "arrayPhysicalRegions",
)

def array_work(summary, accepted):
    for name in ARRAY_COUNTERS:
        assert type(summary.get(name)) is int and summary[name] >= 0, summary
    if accepted:
        assert summary.get("accepted") is True and summary.get("errors") == 0, summary
        for name in ARRAY_COUNTERS:
            assert summary[name] > 0, summary
        # The fixture has exactly one local instance of the 16-element alias.
        assert summary["arrayPhysicalRegions"] == 16, summary
    else:
        assert summary.get("accepted") is False and summary.get("errors", 0) > 0, summary
    return {name: summary[name] for name in ARRAY_COUNTERS}
