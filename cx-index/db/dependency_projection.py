# SPDX-License-Identifier: Apache-2.0
"""Observation-owned projection only, no dependency resolution or condition evaluator."""
import json

import database


def _json(value):
    return json.dumps(value,ensure_ascii=False,sort_keys=True,separators=(",",":"),allow_nan=False)


def _name(value):
    return isinstance(value,str) and bool(value) and "\0" not in value


def project(record):
    package=record["package"]
    metadata=package.get("metadata",{})
    metadata=metadata if isinstance(metadata,dict) else {}
    provider=record["identity"]["provider"]
    features={};components={};clauses=[];issues=[]
    def warn(path,code):
        issues.append({"path":path,"code":code})
    raw_features=metadata.get("features",package.get("features",{}))
    defaults=metadata.get("default-features",package.get("default-features"))
    known_defaults=isinstance(defaults,list) and all(isinstance(x,str) for x in defaults)
    if isinstance(raw_features,dict):
        for name,raw in raw_features.items():
            if not _name(name) or not isinstance(raw,dict):
                warn("features","unrepresented-feature");continue
            default="enabled" if known_defaults and name in defaults else "disabled" if known_defaults else "unknown"
            features[name]=(default,raw)
    elif raw_features is not None:
        warn("features","unrepresented-feature-container")
    raw_components=package.get("components",{})
    if isinstance(raw_components,dict):
        for name,raw in raw_components.items():
            if not _name(name) or not isinstance(raw,dict):
                warn("components","unrepresented-component");continue
            kind=raw.get("kind",raw.get("type"))
            components[name]=(kind if isinstance(kind,str) else None,raw)
    elif raw_components is not None:
        warn("components","unrepresented-component-container")

    def deps(items,path,component=None):
        if not isinstance(items,list):
            warn(path,"unrepresented-dependency-container");return
        for index,raw in enumerate(items):
            position=f"{path}[{index}]"
            if not isinstance(raw,dict) or not _name(raw.get("name")) or "alternatives" in raw:
                warn(position,"unrepresented-dependency");continue
            raw_role=raw.get("role")
            owner_feature=None
            if isinstance(raw_role,str) and raw_role.startswith("feature:"):
                owner_feature=raw_role[len("feature:"):]
                if owner_feature not in features:
                    warn(position,"unrepresented-feature-owner");continue
            role={"runtime":"run","run":"run","build":"build","host":"host","target":"target",
                  "test":"test","optional":"optional","requires":"run","build_requires":"build",
                  "tool_requires":"build","test_requires":"test"}.get(raw_role,"unknown") if isinstance(raw_role,str) else "unknown"
            if provider=="vcpkg" and raw.get("host") is True:
                role="host"
            if role=="unknown" and owner_feature is None:
                warn(position,"unknown-role")
            qualifiers={key:raw[key] for key in ("platform","condition","devDependency","optional") if key in raw}
            known_fields={"name","role","requirement","version","version>=","versionScheme","host",
                "features","default-features","provider","registry","platform","condition","devDependency","optional"}
            unknown_keys=set(raw)-known_fields
            if qualifiers or unknown_keys:
                condition_state="unknown"
                condition=qualifiers if qualifiers else {k:raw[k] for k in sorted(unknown_keys)}
                warn(position,"condition-not-evaluated")
            else:
                condition_state="unconditional"
                condition=None
            constraint=raw.get("requirement",raw.get("version"))
            if not isinstance(constraint,str):
                constraint=None
                if "requirement" in raw or "version" in raw:
                    warn(position,"unknown-constraint")
            if "version>=" in raw and "requirement" not in raw:
                if isinstance(raw["version>="],str): constraint=">="+raw["version>="]
                else: warn(position,"unknown-constraint")
            scheme=raw.get("versionScheme")
            if not isinstance(scheme,str): scheme=None
            default=raw.get("default-features")
            default_state="enabled" if default is True else "disabled" if default is False else "unknown"
            intents=raw.get("features",[])
            if not isinstance(intents,list) or not all(isinstance(x,str) for x in intents):
                warn(position,"unknown-feature-intent");intents=[]
            target={"name":raw["name"],"rawObservation":raw}
            for key in ("provider","registry"):
                if isinstance(raw.get(key),str) and raw[key]: target[key]=raw[key]
            clauses.append({"feature":owner_feature,"component":component,"role":role,
              "rawRole":raw_role if isinstance(raw_role,str) else None,"condition":condition,
              "conditionState":condition_state,"target":target,"constraint":constraint,"scheme":scheme,
              "defaultFeatureState":default_state,"features":intents})
    deps(package.get("dependencies",[]),"package.dependencies")
    for name,(_,raw) in components.items():
        if "dependencies" in raw: deps(raw["dependencies"],f"components.{name}.dependencies",component=name)
    return {"features":features,"components":components,"clauses":clauses,"issues":issues}


def summary(projected):
    return {"status":"partial" if projected["issues"] else "represented-input-only",
      "clauseCount":len(projected["clauses"]),"featureCount":len(projected["features"]),
      "componentCount":len(projected["components"]),"issues":projected["issues"],
      "resolutionPerformed":False,"conditionsEvaluated":False}


def insert(db, observation_id, projected):
    def coord(value,state="unknown"):
        return database.coordinate(db,state) if value is None else database.coordinate(db,"known",value if isinstance(value,str) else _json(value))
    for name,(default,raw) in projected["features"].items():
        db.execute("INSERT INTO feature VALUES(?,?,?,?)",(observation_id,name,default,_json(raw)))
    for name,(kind,raw) in projected["components"].items():
        db.execute("INSERT INTO component VALUES(?,?,?,?)",(observation_id,name,coord(kind),_json(raw)))
    for ordinal,clause in enumerate(projected["clauses"]):
        db.execute("INSERT INTO dependency_clause VALUES(?,?,?,?,'all',?,?,?,NULL,?)",
          (observation_id,ordinal,clause["feature"],clause["component"],clause["role"],coord(clause["rawRole"]),
           coord(clause["condition"],"not-applicable"),clause["conditionState"]))
        db.execute("INSERT INTO dependency_member VALUES(?,?,0,?,?,?,?,?,NULL,NULL,'unresolved')",
          (observation_id,ordinal,_json(clause["target"]),coord(clause["constraint"]),coord(clause["scheme"]),
           clause["defaultFeatureState"],_json(clause["features"])))
