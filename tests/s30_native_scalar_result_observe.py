# SPDX-License-Identifier: Apache-2.0
"""Validate actual Native active-union proof, not an assumed branch state."""
UNION_COUNTERS = (
    "unionLayoutChecks", "unionLifetimeChecks", "unionReadChecks",
    "unionWriteChecks", "unionMergeChecks", "unionPhysicalRegions",
)

def union_work(summary, accepted):
    for name in UNION_COUNTERS:
        assert type(summary.get(name)) is int and summary[name] >= 0, summary
    if accepted:
        assert summary.get("accepted") is True and summary.get("errors") == 0, summary
        # The positive actually declares, switches and observes a physical
        # union; no universal claim about unrelated scalar programs.
        for name in ("unionLayoutChecks", "unionLifetimeChecks",
                     "unionReadChecks", "unionWriteChecks", "unionPhysicalRegions"):
            assert summary[name] > 0, summary
    else:
        assert summary.get("accepted") is False and summary.get("errors", 0) > 0, summary
    return {name: summary[name] for name in UNION_COUNTERS}
