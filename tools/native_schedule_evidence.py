# SPDX-License-Identifier: Apache-2.0
"""Replay a successful ordinary Native package dispatch against the resolved plan."""

# Plan::data serializes the execution inputs. The read-only project plan
# additionally shows selection reasons, source kinds and the prior lock state.
PACKAGE_FIELDS = ("role", "path", "registry", "config", "dependencies", "buildDependencies",
                  "devDependencies", "privateDependencies")


def require(condition, message):
    if not condition:
        raise ValueError(message)


def number(value, label):
    require(type(value) is int and value >= 0, f"invalid dispatch counter {label}")
    return value


def verify_selection(preview, build):
    """Bind every executed package field to the same read-only resolution."""
    plan = build["plan"]
    for key in ("host", "target", "roots", "order", "blockers"):
        require(preview[key] == plan[key], f"changed plan field {key}")
    packages = preview["packages"]
    expected = {name: {field: node[field] for field in PACKAGE_FIELDS} for name, node in packages.items()}
    require(plan["packages"] == expected and not plan["blockers"], "changed selected packages")
    for node in packages.values():
        require(node["selectedVersion"] == node["config"]["version"], "changed package version")
    graph = preview["packageActionGraph"]
    # The resolution CLI records its internal selector. Only the project
    # preview may have this suffix. The build must have selected public CXC.
    prefix, selector = preview["request"].rsplit("/", 1)
    require(selector in ("native-strict", "cxc") and preview["requestedCompiler"] == "cxc" and
            graph["request"] == preview["request"] and
            build["packageActionGraph"] == dict(graph, request=prefix + "/cxc"),
            "resolution and execution package graphs differ")


def verify_schedule(build, jobs):
    """Replay ordinals, including zero-duration work and overlapping siblings."""
    plan, graph, schedule = build["plan"], build["packageActionGraph"], build["nativeSchedule"]
    order, packages = plan["order"], plan["packages"]
    require(0 < len(order) <= 4096 and len(order) == len(packages) and set(order) == set(packages)
            and plan["roots"] == [order[-1]], "invalid package order or root")
    root = order[-1]
    identifiers = ["product/" + name for name in order]
    require(graph["schema"] == "cx-package-action-graph/1" and graph["status"] == "resolved" and
            graph["target"] == plan["target"] and graph["roots"] == [identifiers[-1]] and
            graph["order"] == identifiers and len(graph["actions"]) == len(order), "wrong package graph")
    predecessors = {}
    positions = {name: i for i, name in enumerate(order)}
    for name, key, row in zip(order, identifiers, graph["actions"]):
        package = packages[name]
        deps = set(package["dependencies"] + package["devDependencies"] + package["buildDependencies"])
        require(all(dep in positions and positions[dep] < positions[name] for dep in deps) and
                set(package["privateDependencies"]) <= deps, "missing or forward package prerequisite")
        needed = ["product/" + dep for dep in sorted(deps, key=positions.get)]
        require(row["id"] == key and row["package"] == name and row["needs"] == needed,
                f"wrong dependency binding for {name}")
        predecessors[key] = needed
    predecessors["link/" + root] = [identifiers[-1]]
    selected = {"link/" + root}
    for key, needs in reversed(predecessors.items()):
        require(key in selected, "package outside root closure")
        selected.update(needs)
    count = len(predecessors)
    require(1 <= number(jobs, "jobs") <= 64 and schedule["schema"] == "cx-native-package-schedule/1"
            and schedule["status"] == "succeeded" and schedule["runtimeFailed"] is False
            and schedule["failureOrdinal"] is None and schedule["failureObservedUs"] is None,
            "incomplete dispatch")
    budget = min(jobs, count)
    counters = dict(plannedActions=count, dependencyEdges=sum(map(len, predecessors.values())),
                    requestedJobs=jobs, effectiveJobs=budget, workerLoops=budget, started=count,
                    succeeded=count, failed=0, skipped=0, readyPops=count, readyPushes=count)
    for key, expected in counters.items():
        require(number(schedule[key], key) == expected, f"changed dispatch counter {key}")
    rows = schedule["actions"]
    require(len(rows) == count, "incomplete dispatch rows")
    events = []
    for (key, needs), row in zip(predecessors.items(), rows):
        require(row["id"] == key and row["needs"] == needs and row["status"] == "succeeded" and
                row["kind"] == key.split("/", 1)[0], f"invalid scheduled action {key}")
        for phase in ("start", "finish"):
            events.append((number(row[phase+"Ordinal"], phase), phase, key,
                           number(row[phase+"Us"], phase), number(row["readyUs"], "ready")))
    active, done = set(), {}
    peak = last = 0
    for ordinal, (actual, phase, key, instant, ready) in enumerate(sorted(events), 1):
        require(actual == ordinal and last <= instant, "unordered dispatch events")
        last = instant
        if phase == "start":
            deps = predecessors[key]
            require(all(dep in done for dep in deps) and
                    ready == max((done[dep] for dep in deps), default=0) and ready <= instant,
                    f"premature consumer {key}")
            active.add(key)
            require(len(active) <= budget, "dispatch exceeded worker budget")
            peak = max(peak, len(active))
        else:
            require(key in active, f"finish before start of {key}")
            active.remove(key)
            done[key] = instant
    require(not active and len(done) == count and number(schedule["peakActive"], "peakActive") == peak and
            number(schedule["elapsedUs"], "elapsedUs") >= last, "dispatch did not drain")
    return count
