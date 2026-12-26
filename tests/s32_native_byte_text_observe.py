# SPDX-License-Identifier: Apache-2.0
"""Validate actual selected byte proof for the concrete production storage."""
from s31_native_scalar_collections_observe import ARRAY_COUNTERS, ARRAY_SCOPE
BYTE_SCOPE = "native-core-byte-array-v1"
BYTE_COUNTERS = ("bytePhysicalRegions", "byteReadChecks", "byteWriteChecks")
COUNTERS = ARRAY_COUNTERS + BYTE_COUNTERS

def byte_work(summary, accepted):
    for name in COUNTERS:
        assert type(summary.get(name)) is int and summary[name] >= 0, summary
    if accepted:
        assert summary.get("accepted") is True and summary.get("errors") == 0, summary
        for name in COUNTERS:
            assert summary[name] > 0, summary
        # One actual 64-element byte alias; selected byte access is a subset
        # of checked array accesses, and every selected access here is byte.
        assert summary["arrayPhysicalRegions"] == summary["bytePhysicalRegions"] == 64, summary
        assert summary["byteReadChecks"] == summary["arrayReadChecks"], summary
        assert summary["byteWriteChecks"] == summary["arrayWriteChecks"], summary
    else:
        assert summary.get("accepted") is False and summary.get("errors", 0) > 0, summary
    return {name: summary[name] for name in COUNTERS}
